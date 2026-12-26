#include "debug_adapter_client.hpp"

#include <QFileInfo>
#include <QFileDialog>
#include <QJsonDocument>
#include <QJsonArray>
#include <QRegularExpression>
#include <algorithm>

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

bool DebugAdapterClient::startRemote(const QString& adapterPath, const QString& host, quint16 port, const QString& programPath) {
    static const QRegularExpression hostPattern(QStringLiteral("^[A-Za-z0-9.:-]+$"));
    if (!hostPattern.match(host).hasMatch() || port == 0) {
        emit outputLine(QStringLiteral("Adresse ou port Android invalide."));
        return false;
    }
    if (!programPath.isEmpty() && (!QFileInfo::exists(programPath) || !QFileInfo(programPath).isFile())) {
        emit outputLine(QStringLiteral("Le binaire ELF local sélectionné est introuvable."));
        return false;
    }
    remoteAttach_ = true;
    remoteHost_ = host;
    remotePort_ = port;
    executablePath_ = programPath.isEmpty() ? QString() : QFileInfo(programPath).absoluteFilePath();
    return start(adapterPath, QString());
}

bool DebugAdapterClient::start(const QString& adapterPath, const QString& executablePath) {
    if (process_.state() != QProcess::NotRunning) {
        emit outputLine(QStringLiteral("Une session de débogage est déjà active."));
        return false;
    }
    if (!executablePath.isEmpty()) remoteAttach_ = false;
    if (!remoteAttach_ && (executablePath.isEmpty() || !QFileInfo::exists(executablePath) || !QFileInfo(executablePath).isFile())) {
        emit outputLine(QStringLiteral("Exécutable cible introuvable."));
        return false;
    }
    if (!remoteAttach_) executablePath_ = QFileInfo(executablePath).absoluteFilePath();
    inputBuffer_.clear();
    pendingRequests_.clear();
    sequence_ = 1;
    activeThreadId_ = 0;
    preferredStoppedThreadId_ = 0;
    activeFrameId_ = 0;
    memoryRequests_.clear();
    memoryRequestCounts_.clear();
    activeInstructionPointer_.clear();
    registerScopeReference_ = 0;
    dataBreakpoints_ = QJsonArray{};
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
        {QStringLiteral("pathFormat"), QStringLiteral("path")},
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
            const QString error = message.value(QStringLiteral("message")).toString();
            emit outputLine(QStringLiteral("Échec DAP (%1) : %2").arg(command, error));
            if (command.startsWith(QStringLiteral("readMemory:"))) {
                const QString address = memoryRequests_.take(requestId);
                memoryRequestCounts_.remove(requestId);
                emit memoryUpdated(address, {}, false);
            }
            if (command.startsWith(QStringLiteral("verifyMemoryWrite:"))) {
                const QString address = memoryWriteVerifyAddresses_.take(requestId);
                memoryWriteExpected_.remove(requestId);
                emit memoryWriteCompleted(address, false, QStringLiteral("Écriture non vérifiée : la relecture mémoire a échoué : %1").arg(error));
            }
            if (command.startsWith(QStringLiteral("writeMemory:"))) {
                const QString address = memoryWriteRequests_.take(requestId);
                memoryWriteLengths_.remove(requestId);
                memoryWriteExpected_.remove(requestId);
                emit memoryWriteCompleted(address, false, error);
            }
            if (command.startsWith(QStringLiteral("registerWriteCommand:")) || command.startsWith(QStringLiteral("registerVerify:"))) {
                const QString name = registerWriteRequests_.take(requestId);
                registerWriteExpected_.remove(requestId);
                emit registerWriteCompleted(name, false, error);
            }
            if (command == QStringLiteral("dataBreakpointInfo") || command == QStringLiteral("setDataBreakpoints")) emit breakpointUpdated(QStringLiteral("Watchpoint refusé par LLDB : %1").arg(error));
            return;
        }
        if (command == QStringLiteral("initialize")) {
            adapterCapabilities_ = message.value(QStringLiteral("body")).toObject();
            emit outputLine(QStringLiteral("Adaptateur LLDB-DAP initialisé."));
            if (remoteAttach_) {
                const QString command = QStringLiteral("gdb-remote %1:%2").arg(remoteHost_).arg(remotePort_);
                QJsonObject attachArguments{
                    {QStringLiteral("name"), QStringLiteral("Android remote target")},
                    {QStringLiteral("request"), QStringLiteral("attach")},
                    {QStringLiteral("attachCommands"), QJsonArray{command}},
                    {QStringLiteral("stopOnEntry"), false},
                    {QStringLiteral("commandEscapePrefix"), QStringLiteral("`")}
                };
                if (!executablePath_.isEmpty())
                    attachArguments.insert(QStringLiteral("program"), executablePath_);
                sendRequest(QStringLiteral("attach"), attachArguments);
            } else {
                sendRequest(QStringLiteral("launch"), {
                    {QStringLiteral("program"), executablePath_},
                    {QStringLiteral("cwd"), QFileInfo(executablePath_).absolutePath()},
                    {QStringLiteral("args"), QJsonArray{}},
                    {QStringLiteral("stopOnEntry"), true},
                    {QStringLiteral("commandEscapePrefix"), QStringLiteral("`")}
                });
            }
            return;
        }
        if (command == QStringLiteral("launch") || command == QStringLiteral("attach")) {
            launchResponse_ = true;
            emit outputLine(command == QStringLiteral("attach")
                ? QStringLiteral("Connexion LLDB distante établie.")
                : QStringLiteral("Programme lancé sous le contrôle de LLDB."));
            if (initializedEvent_) sendRequest(QStringLiteral("configurationDone"));
            emit stateChanged(QStringLiteral("Débogage actif"));
            return;
        }
        if (command == QStringLiteral("modules")) {
            emit modulesUpdated(message.value(QStringLiteral("body")).toObject()
                                    .value(QStringLiteral("modules")).toArray());
            return;
        }
        if (command == QStringLiteral("disassemble")) {
            const QJsonArray instructions = message.value(QStringLiteral("body")).toObject()
                                                .value(QStringLiteral("instructions")).toArray();
            emit liveDisassemblyUpdated(instructions);
            emit outputLine(QStringLiteral("Désassemblage du processus : %1 instruction(s) retournée(s) par LLDB-DAP.")
                                .arg(instructions.size()));
            return;
        }
        if (command == QStringLiteral("threads")) {
            const QJsonArray threads = message.value(QStringLiteral("body")).toObject()
                                           .value(QStringLiteral("threads")).toArray();
            activeThreadId_ = 0;
            QJsonObject selectedThread;
            for (const auto& value : threads) {
                const QJsonObject candidate = value.toObject();
                const int candidateId = candidate.value(QStringLiteral("id")).toInt();
                if (candidateId <= 0) continue;
                if (candidateId == preferredStoppedThreadId_) {
                    selectedThread = candidate;
                    break;
                }
                if (selectedThread.isEmpty()) selectedThread = candidate;
            }
            if (!selectedThread.isEmpty()) {
                activeThreadId_ = selectedThread.value(QStringLiteral("id")).toInt();
                emit outputLine(QStringLiteral("Thread actif : %1 (%2)")
                    .arg(activeThreadId_).arg(selectedThread.value(QStringLiteral("name")).toString()));
                requestStackTrace(activeThreadId_);
            } else {
                emit outputLine(QStringLiteral("LLDB-DAP n'a fourni aucun identifiant de thread valide pour le processus arrêté."));
            }
            preferredStoppedThreadId_ = 0;
            return;
        }
        if (command == QStringLiteral("stackTrace")) {
            const QJsonArray frames = message.value(QStringLiteral("body")).toObject()
                                          .value(QStringLiteral("stackFrames")).toArray();
            emit outputLine(QStringLiteral("Pile d'appels : %1 frame(s)").arg(frames.size()));
            for (const auto& value : frames) {
                const auto frame = value.toObject();
                if (activeFrameId_ == 0) {
                    activeFrameId_ = frame.value(QStringLiteral("id")).toInt();
                    activeInstructionPointer_ = frame.value(QStringLiteral("instructionPointerReference")).toString();
                }
                const auto source = frame.value(QStringLiteral("source")).toObject();
                emit outputLine(QStringLiteral("#%1 0x%2 %3 — %4:%5")
                    .arg(frame.value(QStringLiteral("id")).toInt())
                    .arg(frame.value(QStringLiteral("instructionPointerReference")).toString())
                    .arg(frame.value(QStringLiteral("name")).toString())
                    .arg(source.value(QStringLiteral("path")).toString())
                    .arg(frame.value(QStringLiteral("line")).toInt()));
            }
            if (!frames.isEmpty()) requestScopes(activeFrameId_);
        }
        if (command == QStringLiteral("scopes")) {
            const auto scopes = message.value(QStringLiteral("body")).toObject().value(QStringLiteral("scopes")).toArray();
            for (const auto& scopeValue : scopes) {
                const auto scope = scopeValue.toObject();
                if (scope.value(QStringLiteral("name")).toString().contains(QStringLiteral("register"), Qt::CaseInsensitive)) {
                    const int ref = scope.value(QStringLiteral("variablesReference")).toInt();
                    if (ref) { registerScopeReference_ = ref; requestVariables(ref); }
                }
            }
        }
        if (command == QStringLiteral("variables")) {
            const auto vars = message.value(QStringLiteral("body")).toObject().value(QStringLiteral("variables")).toArray();
            emit registersUpdated(vars);
        }
        if (command.startsWith(QStringLiteral("readMemory:"))) {
            const QString address = memoryRequests_.take(requestId);
            const int requestedCount = memoryRequestCounts_.take(requestId);
            const auto body = message.value(QStringLiteral("body")).toObject();
            const QByteArray bytes = QByteArray::fromBase64(body.value(QStringLiteral("data")).toString().toLatin1());
            const bool readable = !bytes.isEmpty();
            emit memoryUpdated(address, bytes, readable);
            const int unreadableBytes = body.value(QStringLiteral("unreadableBytes")).toInt();
            if (!readable) {
                emit outputLine(QStringLiteral("Lecture mémoire refusée ou sans octet lisible à %1.").arg(address));
            } else if (bytes.size() < requestedCount || unreadableBytes > 0) {
                emit outputLine(QStringLiteral("Lecture mémoire partielle à %1 : %2/%3 octets lisibles, %4 octet(s) illisible(s).")
                    .arg(address).arg(bytes.size()).arg(requestedCount).arg(unreadableBytes));
            }
        }
        if (command.startsWith(QStringLiteral("writeMemory:"))) {
            const QString address = memoryWriteRequests_.take(requestId);
            const int expectedLength = memoryWriteLengths_.take(requestId);
            const int written = message.value(QStringLiteral("body")).toObject().value(QStringLiteral("bytesWritten")).toInt();
            const QByteArray expectedBytes = memoryWriteExpected_.take(requestId);
            if (written != expectedLength || expectedBytes.size() != expectedLength) {
                emit memoryWriteCompleted(address, false,
                    QStringLiteral("Écriture partielle ou incohérente : %1/%2 octets.").arg(written).arg(expectedLength));
            } else {
                const int verifyId = sequence_++;
                QJsonObject verifyArgs{{QStringLiteral("memoryReference"), address},
                                       {QStringLiteral("count"), expectedLength}};
                QJsonObject verifyRequest{{QStringLiteral("seq"), verifyId},
                    {QStringLiteral("type"), QStringLiteral("request")},
                    {QStringLiteral("command"), QStringLiteral("readMemory")},
                    {QStringLiteral("arguments"), verifyArgs}};
                const QByteArray verifyPayload = QJsonDocument(verifyRequest).toJson(QJsonDocument::Compact);
                process_.write("Content-Length: " + QByteArray::number(verifyPayload.size()) + "\r\n\r\n" + verifyPayload);
                pendingRequests_.insert(verifyId, QStringLiteral("verifyMemoryWrite:%1").arg(address));
                memoryWriteExpected_.insert(verifyId, expectedBytes);
                memoryWriteVerifyAddresses_.insert(verifyId, address);
            }
        }
        if (command.startsWith(QStringLiteral("verifyMemoryWrite:"))) {
            const QString address = memoryWriteVerifyAddresses_.take(requestId);
            const QByteArray expectedBytes = memoryWriteExpected_.take(requestId);
            const auto body = message.value(QStringLiteral("body")).toObject();
            const QByteArray actualBytes = QByteArray::fromBase64(body.value(QStringLiteral("data")).toString().toLatin1());
            const bool verified = !expectedBytes.isEmpty() && actualBytes == expectedBytes;
            emit memoryWriteCompleted(address, verified, verified
                ? QStringLiteral("%1 octet(s) écrits puis relus : contenu identique.").arg(actualBytes.size())
                : QStringLiteral("Échec de vérification : les octets relus ne correspondent pas aux octets écrits."));
            if (verified) emit memoryUpdated(address, actualBytes, true);
        }
        if (command.startsWith(QStringLiteral("registerWriteCommand:"))) {
            const QString name = registerWriteRequests_.value(requestId);
            const QString expected = registerWriteExpected_.value(requestId);
            const int verifyId = sequence_++;
            QJsonObject verifyArgs{{QStringLiteral("expression"), QStringLiteral("$") + name},
                                   {QStringLiteral("frameId"), activeFrameId_},
                                   {QStringLiteral("context"), QStringLiteral("repl")}};
            QJsonObject verifyRequest{{QStringLiteral("seq"), verifyId},
                {QStringLiteral("type"), QStringLiteral("request")},
                {QStringLiteral("command"), QStringLiteral("evaluate")},
                {QStringLiteral("arguments"), verifyArgs}};
            const QByteArray verifyPayload = QJsonDocument(verifyRequest).toJson(QJsonDocument::Compact);
            process_.write("Content-Length: " + QByteArray::number(verifyPayload.size()) + "\r\n\r\n" + verifyPayload);
            pendingRequests_.insert(verifyId, QStringLiteral("registerVerify:%1").arg(name));
            registerWriteRequests_.insert(verifyId, name);
            registerWriteExpected_.insert(verifyId, expected);
            registerWriteRequests_.remove(requestId);
            registerWriteExpected_.remove(requestId);
        }
        if (command.startsWith(QStringLiteral("registerVerify:"))) {
            const QString name = registerWriteRequests_.take(requestId);
            const QString expectedText = registerWriteExpected_.take(requestId);
            bool expectedOk = false;
            const qulonglong expected = expectedText.toULongLong(&expectedOk, 0);
            const QString result = message.value(QStringLiteral("body")).toObject()
                                       .value(QStringLiteral("result")).toString();
            auto match = QRegularExpression(QStringLiteral("0x[0-9a-fA-F]+")).match(result);
            QString actualText;
            if (match.hasMatch()) {
                actualText = match.captured(0);
            } else {
                match = QRegularExpression(QStringLiteral("=\\s*([0-9]+)")).match(result);
                if (match.hasMatch()) actualText = match.captured(1);
                else {
                    match = QRegularExpression(QStringLiteral("^\\s*([0-9]+)\\s*$")).match(result);
                    if (match.hasMatch()) actualText = match.captured(1);
                }
            }
            bool actualOk = false;
            const qulonglong actual = actualText.isEmpty() ? 0 : actualText.toULongLong(&actualOk, 0);
            const bool verified = expectedOk && actualOk && expected == actual;
            emit registerWriteCompleted(name, verified, verified
                ? QStringLiteral("Registre modifié et relu : %1.").arg(match.captured(0))
                : QStringLiteral("La relecture du registre ne correspond pas à la valeur demandée : %1.").arg(result));
            if (verified && activeFrameId_) requestScopes(activeFrameId_);
        }
        if (command == QStringLiteral("dataBreakpointInfo")) {
            const QJsonObject body = message.value(QStringLiteral("body")).toObject();
            const QString dataId = body.value(QStringLiteral("dataId")).toString();
            const QJsonArray accessTypes = body.value(QStringLiteral("accessTypes")).toArray();
            bool canWrite = false;
            for (const auto& access : accessTypes) if (access.toString() == QStringLiteral("write")) canWrite = true;
            if (dataId.isEmpty() || !canWrite) {
                emit breakpointUpdated(QStringLiteral("LLDB ne fournit pas de watchpoint en écriture pour cette adresse."));
            } else {
                dataBreakpoints_.append(QJsonObject{{QStringLiteral("dataId"), dataId}, {QStringLiteral("accessType"), QStringLiteral("write")}});
                sendRequest(QStringLiteral("setDataBreakpoints"), {{QStringLiteral("breakpoints"), dataBreakpoints_}});
            }
        }
        if (command == QStringLiteral("setDataBreakpoints")) {
            const auto points = message.value(QStringLiteral("body")).toObject().value(QStringLiteral("breakpoints")).toArray();
            int verified = 0;
            QString failure;
            for (const auto& pointValue : points) {
                const QJsonObject point = pointValue.toObject();
                if (point.value(QStringLiteral("verified")).toBool()) ++verified;
                else if (failure.isEmpty()) failure = point.value(QStringLiteral("message")).toString();
            }
            if (verified == points.size() && !points.isEmpty()) {
                emit breakpointUpdated(QStringLiteral("LLDB a installé et vérifié %1 watchpoint(s). Le caractère matériel dépend du backend et de l’architecture.").arg(verified));
            } else {
                emit breakpointUpdated(QStringLiteral("Watchpoint non confirmé par LLDB (%1/%2 vérifié(s)) : %3")
                    .arg(verified).arg(points.size()).arg(failure));
            }
        }
        if (command == QStringLiteral("setBreakpoints")) {
            emit breakpointUpdated(QStringLiteral("Réponse du moteur : %1 point(s) reconnu(s).")
                .arg(message.value(QStringLiteral("body")).toObject().value(QStringLiteral("breakpoints")).toArray().size()));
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
        activeThreadId_ = 0;
        preferredStoppedThreadId_ = body.value(QStringLiteral("threadId")).toInt();
        activeFrameId_ = 0;
        activeInstructionPointer_.clear();
        registerScopeReference_ = 0;
        emit stateChanged(QStringLiteral("En pause"));
        emit outputLine(QStringLiteral("Arrêt : %1").arg(body.value(QStringLiteral("reason")).toString()));
        requestThreads();
        requestModules();
    } else if (event == QStringLiteral("continued")) {
        emit stateChanged(QStringLiteral("Exécution"));
    } else if (event == QStringLiteral("output")) {
        emit outputLine(body.value(QStringLiteral("output")).toString().trimmed());
    } else if (event == QStringLiteral("terminated") || event == QStringLiteral("exited")) {
        emit stateChanged(QStringLiteral("Programme terminé"));
    } else if (event == QStringLiteral("thread")) {
        const QString reason = body.value(QStringLiteral("reason")).toString();
        emit outputLine(QStringLiteral("Événement thread : %1").arg(reason));
        if (reason == QStringLiteral("exited") &&
            body.value(QStringLiteral("threadId")).toInt() == activeThreadId_) {
            activeThreadId_ = 0;
            preferredStoppedThreadId_ = 0;
        }
        requestThreads();
    }
}

void DebugAdapterClient::requestScopes(int frameId) {
    sendRequest(QStringLiteral("scopes"), {{QStringLiteral("frameId"), frameId}});
}
void DebugAdapterClient::requestVariables(int variablesReference) {
    sendRequest(QStringLiteral("variables"), {{QStringLiteral("variablesReference"), variablesReference}});
}

void DebugAdapterClient::requestModules() {
    if (!adapterCapabilities_.value(QStringLiteral("supportsModulesRequest")).toBool()) {
        emit outputLine(QStringLiteral("L'adaptateur LLDB-DAP ne déclare pas supportsModulesRequest."));
        emit modulesUpdated({});
        return;
    }
    sendRequest(QStringLiteral("modules"), {
        {QStringLiteral("startModule"), 0},
        {QStringLiteral("moduleCount"), 10000}
    });
}

void DebugAdapterClient::requestLiveDisassembly() {
    if (!activeFrameId_ || activeInstructionPointer_.isEmpty()) {
        emit outputLine(QStringLiteral("Désassemblage direct impossible : aucun frame arrêté avec adresse d'instruction."));
        emit liveDisassemblyUpdated({});
        return;
    }
    if (!adapterCapabilities_.value(QStringLiteral("supportsDisassembleRequest")).toBool()) {
        emit outputLine(QStringLiteral("LLDB-DAP ne déclare pas supportsDisassembleRequest : désassemblage direct indisponible."));
        emit liveDisassemblyUpdated({});
        return;
    }
    sendRequest(QStringLiteral("disassemble"), {
        {QStringLiteral("memoryReference"), activeInstructionPointer_},
        {QStringLiteral("instructionCount"), 96},
        {QStringLiteral("resolveSymbols"), true}
    });
}

void DebugAdapterClient::refreshRegisters() {
    if (activeFrameId_) requestScopes(activeFrameId_);
    else emit outputLine(QStringLiteral("Les registres sont disponibles uniquement lorsque le processus est arrêté."));
}
void DebugAdapterClient::readMemory(const QString& address, int count) {
    if (!adapterCapabilities_.value(QStringLiteral("supportsReadMemoryRequest")).toBool()) {
        emit memoryUpdated(address, {}, false);
        emit outputLine(QStringLiteral("LLDB-DAP ne déclare pas supportsReadMemoryRequest."));
        return;
    }
    if (!activeFrameId_ || count < 1 || count > 4096) {
        emit memoryUpdated(address, {}, false);
        return;
    }
    const int id = sequence_++;
    QJsonObject args{{QStringLiteral("memoryReference"), address}, {QStringLiteral("count"), count}};
    QJsonObject request{{QStringLiteral("seq"), id}, {QStringLiteral("type"), QStringLiteral("request")},
        {QStringLiteral("command"), QStringLiteral("readMemory")}, {QStringLiteral("arguments"), args}};
    const QByteArray payload = QJsonDocument(request).toJson(QJsonDocument::Compact);
    process_.write("Content-Length: " + QByteArray::number(payload.size()) + "\r\n\r\n" + payload);
    pendingRequests_.insert(id, QStringLiteral("readMemory:%1").arg(address));
    memoryRequests_.insert(id, address);
    memoryRequestCounts_.insert(id, count);
}

void DebugAdapterClient::writeMemory(const QString& address, const QByteArray& bytes) {
    if (!adapterCapabilities_.value(QStringLiteral("supportsWriteMemoryRequest")).toBool() ||
        !adapterCapabilities_.value(QStringLiteral("supportsReadMemoryRequest")).toBool()) {
        emit memoryWriteCompleted(address, false,
            QStringLiteral("Écriture refusée : LLDB-DAP doit prendre en charge writeMemory et readMemory pour vérifier le résultat."));
        return;
    }
    if (!activeFrameId_ || address.trimmed().isEmpty() || bytes.isEmpty() || bytes.size() > 4096) {
        emit memoryWriteCompleted(address, false, QStringLiteral("Écriture refusée : session en pause, adresse valide et 1 à 4096 octets requis."));
        return;
    }
    const int id = sequence_++;
    QJsonObject args{{QStringLiteral("memoryReference"), address.trimmed()},
                     {QStringLiteral("data"), QString::fromLatin1(bytes.toBase64())},
                     {QStringLiteral("allowPartial"), false}};
    QJsonObject request{{QStringLiteral("seq"), id}, {QStringLiteral("type"), QStringLiteral("request")},
        {QStringLiteral("command"), QStringLiteral("writeMemory")}, {QStringLiteral("arguments"), args}};
    const QByteArray payload = QJsonDocument(request).toJson(QJsonDocument::Compact);
    process_.write("Content-Length: " + QByteArray::number(payload.size()) + "\r\n\r\n" + payload);
    pendingRequests_.insert(id, QStringLiteral("writeMemory:%1").arg(address));
    memoryWriteRequests_.insert(id, address);
    memoryWriteLengths_.insert(id, bytes.size());
    memoryWriteExpected_.insert(id, bytes);
}
void DebugAdapterClient::setRegisterValue(const QString& name, const QString& value) {
    static const QRegularExpression registerPattern(QStringLiteral("^[A-Za-z][A-Za-z0-9]*$"));
    static const QRegularExpression valuePattern(QStringLiteral("^(0[xX][0-9A-Fa-f]+|[0-9]+)$"));
    const QString registerName = name.trimmed();
    const QString registerValue = value.trimmed();
    if (!activeFrameId_ || !registerPattern.match(registerName).hasMatch() ||
        !valuePattern.match(registerValue).hasMatch()) {
        emit registerWriteCompleted(name, false, QStringLiteral("Registre valide, valeur décimale ou hexadécimale et processus en pause requis."));
        return;
    }
    // LLDB restores registers after expression evaluation. Use its native
    // register-write command through LLDB-DAP's documented REPL escape prefix.
    const int id = sequence_++;
    const QString command = QChar(96) + QStringLiteral("register write %1 %2").arg(registerName, registerValue) + QChar(96);
    QJsonObject args{{QStringLiteral("expression"), command},
                     {QStringLiteral("frameId"), activeFrameId_},
                     {QStringLiteral("context"), QStringLiteral("repl")}};
    QJsonObject request{{QStringLiteral("seq"), id}, {QStringLiteral("type"), QStringLiteral("request")},
        {QStringLiteral("command"), QStringLiteral("evaluate")}, {QStringLiteral("arguments"), args}};
    const QByteArray payload = QJsonDocument(request).toJson(QJsonDocument::Compact);
    process_.write("Content-Length: " + QByteArray::number(payload.size()) + "\r\n\r\n" + payload);
    pendingRequests_.insert(id, QStringLiteral("registerWriteCommand:%1").arg(registerName));
    registerWriteRequests_.insert(id, registerName);
    registerWriteExpected_.insert(id, registerValue);
}
void DebugAdapterClient::addHardwareWatchpoint(const QString& address) {
    if (!activeFrameId_ || address.trimmed().isEmpty() ||
        !adapterCapabilities_.value(QStringLiteral("supportsDataBreakpoints")).toBool() ||
        !adapterCapabilities_.value(QStringLiteral("supportsDataBreakpointBytes")).toBool()) {
        emit breakpointUpdated(QStringLiteral("Watchpoint indisponible : processus en pause et capacités DAP data-breakpoints/bytes requises."));
        return;
    }
    const int id = sequence_++;
    QJsonObject args{{QStringLiteral("name"), address.trimmed()},
                     {QStringLiteral("frameId"), activeFrameId_},
                     {QStringLiteral("bytes"), 1},
                     {QStringLiteral("asAddress"), true}};
    QJsonObject request{{QStringLiteral("seq"), id}, {QStringLiteral("type"), QStringLiteral("request")},
        {QStringLiteral("command"), QStringLiteral("dataBreakpointInfo")}, {QStringLiteral("arguments"), args}};
    const QByteArray payload = QJsonDocument(request).toJson(QJsonDocument::Compact);
    process_.write("Content-Length: " + QByteArray::number(payload.size()) + "\r\n\r\n" + payload);
    pendingRequests_.insert(id, QStringLiteral("dataBreakpointInfo"));
}

void DebugAdapterClient::toggleSourceBreakpoint(const QString& sourcePath, int line) {
    if (sourcePath.isEmpty() || line < 1) return;
    auto& lines = sourceBreakpoints_[sourcePath];
    if (lines.contains(line)) lines.remove(line); else lines.insert(line);
    QJsonArray points;
    QList<int> sorted = lines.values();
    std::sort(sorted.begin(), sorted.end());
    for (int value : sorted) points.append(QJsonObject{{QStringLiteral("line"), value}});
    sendRequest(QStringLiteral("setBreakpoints"), {{QStringLiteral("source"), QJsonObject{{QStringLiteral("path"), sourcePath}}},
        {QStringLiteral("breakpoints"), points}, {QStringLiteral("sourceModified"), false}});
    emit breakpointUpdated(QStringLiteral("%1:%2 — %3").arg(sourcePath).arg(line)
        .arg(lines.contains(line) ? QStringLiteral("activation demandée") : QStringLiteral("suppression demandée")));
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
