#pragma once

#include <QObject>
#include <QProcess>
#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QString>

class DebugAdapterClient final : public QObject {
    Q_OBJECT
public:
    explicit DebugAdapterClient(QObject* parent = nullptr);
    bool start(const QString& adapterPath, const QString& executablePath);
    void continueExecution();
    void pauseExecution();
    void stepOver();
    void stepInto();
    void stepOut();
    void stop();

signals:
    void outputLine(const QString& line);
    void stateChanged(const QString& state);

private:
    void sendRequest(const QString& command, const QJsonObject& arguments = {});
    void consumeOutput();
    void handleMessage(const QJsonObject& message);
    void requestThreads();
    void requestStackTrace(int threadId);

    QProcess process_;
    QByteArray inputBuffer_;
    int sequence_{1};
    int activeThreadId_{0};
    QString executablePath_;
    QHash<int, QString> pendingRequests_;
    bool initializedEvent_{false};
    bool launchResponse_{false};
};
