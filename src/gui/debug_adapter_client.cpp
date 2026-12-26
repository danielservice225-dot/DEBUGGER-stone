#include "debug_adapter_client.hpp"

#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QRegularExpression>

DebugAdapterClient::DebugAdapterClient(QObject* parent) : QObject(parent) {
    connect(&process_, &QProcess::readyReadStandardOutput, this, &DebugAdapterClient::consumeOutput);
    connect(&process_, &QProcess::readyReadStandardError, this, [this] {
        const auto data = QString::fromUtf8(process_.readAllStandardError()).trimmed();
        if (!data.isEmpty()) emit outputLine(QStringLiteral("[LLDB] ") + data);
    });
    connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        emit outputLine(QStringLiteral("Erreur LLDB-DAP : ") + process_.errorString());
        emit stateChanged(QStringLiteral("Erreur"));
    });
    connect(&process_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus) {
        emit outputLine(QStringLiteral("LLDB-DAP terminé (code %1).").arg(code));
        emit stateChanged(QStringLiteral("Arrêté"));
    });
}

bool DebugAdapterClient::start(const QString& adapterPath, const QString& executablePath) {
    if (process_.state() != QProcess::NotRunning) {
        emit outputLine(QStringLiteral("Une session de débogage est déjà active."));
        return false;
    }
    if (!QFileInfo::exists(executablePath) || !QFileInfo(executablePath).isFile()) {
        emit outputLine(QStringLiteral("Exécutable cible introuvable."));
        return false;
    }
    executablePath_ = QFileInfo(executablePath).absoluteFilePath();
    inputBuffer_.clear();
    pendingRequests_.clear();
    sequence_ = 1;
    activeThreadId_ = 0;
    initializedEvent_ = false;
    launchResponse_ = false;
    process_.setProcessChannelMode(QProcess::SeparateChannels);
    process_.start(adapterPath, QStringList{});
    if (!process_.waitForStarted(3000)) {
        emit outputLine(QStringLiteral("Impossible de démarrer LLDB-DAP : ") + process_.errorString());
        return false;
    }
    emit stateChanged(QStringLiteral("Initialisation LLDB-DAP"));
    QJsonObject args{
        {QStringLiteral("clientID"), QStringLiteral("DEBUGGER-stone")},
        {QStringLiteral("clientName"), QStringLiteral("DEBUGGER-stone")},
        {QStringLiteral("adapterID"), QStringLiteral("lldb")},
        {QStringLiteral("linesStartAt1"), true},
        {QStringLiteral("columnsStartAt1"), true},
        {QStringLiteral("supportsVariableType"), true},
        {QStringLiteral("supportsRunInTerminalRequest"), false},
        {QStringLiteral("locale"), QStringLiteral("fr-FR")}
    };
    sendRequest(QStringLiteral("initialize"), args);
    return true;
}

void DebugAdapterClient::sendRequest(const QString& command, const QJsonObject& arguments) {
    if (process_.state() == QProcess::NotRunning) return;
    const int requestId = sequence_++;
    QJsonObject request{
        {QStringLiteral("seq"), requestId},
        {QStringLiteral("type"), QStringLiteral("request")},
        {QStringLiteral("command"), command},
        {QStringLiteral("arguments"), arguments}
    };
    const QByteArray payload = QJsonDocument(request).toJson(QJsonDocument::Compact);
    const QByteArray frame = "Content-Length: " + QByteArray::number(payload.size()) + "\r\n\r\n" + payload;
    process_.write(frame);
    pendingRequests_.insert(requestId, command);
}

void DebugAdapterClient::consumeOutput() {
    inputBuffer_.append(process_.readAllStandardOutput());
    for (;;) {
        const qsizetype separator = inputBuffer_.indexOf("\r\n\r\n");
        if (separator < 0) return;
        const QByteArray header = inputBuffer_.left(separator);
        const QRegularExpression lengthExpression(QStringLiteral("Content-Length\\s*:\\s*(\\d+)"),
                                                   QRegularExpression::CaseInsensitiveOption);
        const auto match = lengthExpression.match(QString::fromLatin1(header));
        if (!match.hasMatch()) {
            emit outputLine(QStringLiteral("Trame DAP invalide : en-tête Content-Length absent."));
            inputBuffer_.remove(0, separator + 4);
            continue;
        }
        bool ok = false;
        const qsizetype length = match.captured(1).toLongLong(&ok);
        if (!ok || length < 0 || length > 16 * 1024 * 1024) {
            emit outputLine(QStringLiteral("Trame DAP rejetée : taille invalide."));
            inputBuffer_.clear();
            return;
        }
        const qsizetype frameLength = separator + 4 + length;
        if (inputBuffer_.size() < frameLength) return;
        const QByteArray payload = inputBuffer_.mid(separator + 4, length);
        inputBuffer_.remove(0, frameLength);
        const auto document = QJsonDocument::fromJson(payload);
        if (!document.isObject()) {
            emit outputLine(QStringLiteral("Message JSON DAP invalide."));
            continue;
        }
        handleMessage(document.object());
    }
}

void DebugAdapterClient::handleMessage(const QJsonObject& message) {
    const QString type = message.value(QStringLiteral("type")).toString();
    if (type == QStringLiteral("response")) {
        const int requestId = message.value(QStringLiteral("request_seq")).toInt();
        const QString command = pendingRequests_.take(requestId);
        const bool success = message.value(QStringLiteral("success")).toBool();
        if (!success) {
            emit outputLine(QStringLiteral("Échec DAP (%1) : %2")
                .arg(command, message.value(QStringLiteral("message")).toString()));
            return;
        }
        if (command == QStringLiteral("initialize")) {
            emit outputLine(QStringLiteral("Adaptateur LLDB-DAP initialisé."));
            sendRequest(QStringLiteral("launch"), {
                {QStringLiteral("program"), executablePath_},
                {QStringLiteral("cwd"), QFileInfo(executablePath_).absolutePath()},
                {QStringLiteral("args"), QJsonArray{}},
                {QStringLiteral("stopOnEntry"), true}
            });
            return;
        }
        if (command == QStringLiteral("launch")) {
            launchResponse_ = true;
            emit outputLine(QStringLiteral("Programme lancé sous le contrôle de LLDB."));
            if (initializedEvent_) sendRequest(QStringLiteral("configurationDone"));
            emit stateChanged(QStringLiteral("Débogage actif"));
            return;
        }
        if (command == QStringLiteral("threads")) {
            const QJsonArray threads = message.value(QStringLiteral("body")).toObject()
                                           .value(QStringLiteral("threads")).toArray();
            if (!threads.isEmpty()) {
                const QJsonObject thread = threads.first().toObject();
                activeThreadId_ = thread.value(QStringLiteral("id")).toInt();
                emit outputLine(QStringLiteral("Thread actif : %1 (%2)")
                    .arg(activeThreadId_).arg(thread.value(QStringLiteral("name")).toString()));
                requestStackTrace(activeThreadId_);
            }
            return;
        }
        if (command == QStringLiteral("stackTrace")) {
            const QJsonArray frames = message.value(QStringLiteral("body")).toObject()
                                          .value(QStringLiteral("stackFrames")).toArray();
            emit outputLine(QStringLiteral("Pile d'appels : %1 frame(s)").arg(frames.size()));
            for (const auto& value : frames) {
                const auto frame = value.toObject();
                const auto source = frame.value(QStringLiteral("source")).toObject();
                emit outputLine(QStringLiteral("#%1 0x%2 %3 — %4:%5")
                    .arg(frame.value(QStringLiteral("id")).toInt())
                    .arg(frame.value(QStringLiteral("instructionPointerReference")).toString())
                    .arg(frame.value(QStringLiteral("name")).toString())
                    .arg(source.value(QStringLiteral("path")).toString())
                    .arg(frame.value(QStringLiteral("line")).toInt()));
            }
        }
        if (command == QStringLiteral("continue") || command == QStringLiteral("next") ||
            command == QStringLiteral("stepIn") || command == QStringLiteral("stepOut"))
            emit stateChanged(QStringLiteral("Exécution"));
        return;
    }

    if (type != QStringLiteral("event")) return;
    const QString event = message.value(QStringLiteral("event")).toString();
    const QJsonObject body = message.value(QStringLiteral("body")).toObject();
    if (event == QStringLiteral("initialized")) {
        initializedEvent_ = true;
        if (launchResponse_) sendRequest(QStringLiteral("configurationDone"));
    } else if (event == QStringLiteral("stopped")) {
        emit stateChanged(QStringLiteral("En pause"));
        emit outputLine(QStringLiteral("Arrêt : %1").arg(body.value(QStringLiteral("reason")).toString()));
        requestThreads();
    } else if (event == QStringLiteral("continued")) {
        emit stateChanged(QStringLiteral("Exécution"));
    } else if (event == QStringLiteral("output")) {
        emit outputLine(body.value(QStringLiteral("output")).toString().trimmed());
    } else if (event == QStringLiteral("terminated") || event == QStringLiteral("exited")) {
        emit stateChanged(QStringLiteral("Programme terminé"));
    } else if (event == QStringLiteral("thread")) {
        emit outputLine(QStringLiteral("Événement thread : %1").arg(body.value(QStringLiteral("reason")).toString()));
        requestThreads();
    }
}

void DebugAdapterClient::requestThreads() {
    sendRequest(QStringLiteral("threads"));
}

void DebugAdapterClient::requestStackTrace(int threadId) {
    sendRequest(QStringLiteral("stackTrace"), {{QStringLiteral("threadId"), threadId},
                                                {QStringLiteral("startFrame"), 0},
                                                {QStringLiteral("levels"), 64}});
}

void DebugAdapterClient::continueExecution() {
    if (activeThreadId_) sendRequest(QStringLiteral("continue"), {{QStringLiteral("threadId"), activeThreadId_}});
}
void DebugAdapterClient::pauseExecution() {
    if (activeThreadId_) sendRequest(QStringLiteral("pause"), {{QStringLiteral("threadId"), activeThreadId_}});
}
void DebugAdapterClient::stepOver() {
    if (activeThreadId_) sendRequest(QStringLiteral("next"), {{QStringLiteral("threadId"), activeThreadId_}});
}
void DebugAdapterClient::stepInto() {
    if (activeThreadId_) sendRequest(QStringLiteral("stepIn"), {{QStringLiteral("threadId"), activeThreadId_}});
}
void DebugAdapterClient::stepOut() {
    if (activeThreadId_) sendRequest(QStringLiteral("stepOut"), {{QStringLiteral("threadId"), activeThreadId_}});
}
void DebugAdapterClient::stop() {
    if (process_.state() == QProcess::NotRunning) return;
    sendRequest(QStringLiteral("disconnect"), {{QStringLiteral("restart"), false},
                                                {QStringLiteral("terminateDebuggee"), true}});
    process_.terminate();
}
