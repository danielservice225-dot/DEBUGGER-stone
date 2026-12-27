#pragma once

#include <QObject>
#include <QProcess>
#include <QByteArray>
#include <QSet>
#include <QHash>
#include <QJsonObject>
#include <QJsonArray>
#include <QByteArray>
#include <QString>

class DebugAdapterClient final : public QObject {
    Q_OBJECT
public:
    explicit DebugAdapterClient(QObject* parent = nullptr);
    bool start(const QString& adapterPath, const QString& executablePath);
    bool startRemote(const QString& adapterPath, const QString& host, quint16 port, const QString& programPath = QString());
    void continueExecution();
    void pauseExecution();
    void stepOver();
    void stepInto();
    void stepOut();
    void stop();
    void refreshRegisters();
    void requestModules();
    void requestLiveDisassembly();
    void readMemory(const QString& address, int count = 256);
    void writeMemory(const QString& address, const QByteArray& bytes);
    void setRegisterValue(const QString& name, const QString& value);
    void addHardwareWatchpoint(const QString& address);
    void toggleSourceBreakpoint(const QString& sourcePath, int line);

signals:
    void outputLine(const QString& line);
    void stateChanged(const QString& state);
    void registersUpdated(const QJsonArray& registers);
    void modulesUpdated(const QJsonArray& modules);
    void liveDisassemblyUpdated(const QJsonArray& instructions);
    void memoryUpdated(const QString& address, const QByteArray& bytes, bool success);
    void breakpointUpdated(const QString& message);
    void memoryWriteCompleted(const QString& address, bool success, const QString& message);
    void registerWriteCompleted(const QString& name, bool success, const QString& message);

private:
    void sendRequest(const QString& command, const QJsonObject& arguments = {});
    void consumeOutput();
    void handleMessage(const QJsonObject& message);
    void requestThreads();
    void requestStackTrace(int threadId);
    void requestScopes(int frameId);
    void requestVariables(int variablesReference);

    QProcess process_;
    QByteArray inputBuffer_;
    int sequence_{1};
    int activeThreadId_{0};
    int preferredStoppedThreadId_{0};
    int activeFrameId_{0};
    QString activeInstructionPointer_;
    QHash<int, QString> memoryRequests_;
    QHash<int, int> memoryRequestCounts_;
    QHash<int, QString> memoryWriteRequests_;
    QHash<int, int> memoryWriteLengths_;
    QHash<int, QByteArray> memoryWriteExpected_;
    QHash<int, QString> memoryWriteVerifyAddresses_;
    QHash<int, QString> registerWriteRequests_;
    QHash<int, QString> registerWriteExpected_;
    int registerScopeReference_{0};
    QJsonObject adapterCapabilities_;
    QJsonArray dataBreakpoints_;
    QHash<QString, QSet<int>> sourceBreakpoints_;
    QString executablePath_;
    QHash<int, QString> pendingRequests_;
    bool initializedEvent_{false};
    bool launchResponse_{false};
    bool remoteAttach_{false};
    QString remoteHost_;
    quint16 remotePort_{0};
};
