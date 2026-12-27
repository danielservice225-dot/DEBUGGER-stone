#pragma once

#include <QString>
#include <cstdint>
#include <sys/types.h>

class AndroidLocalDebugger final {
public:
    AndroidLocalDebugger() = default;
    ~AndroidLocalDebugger();
    AndroidLocalDebugger(const AndroidLocalDebugger&) = delete;
    AndroidLocalDebugger& operator=(const AndroidLocalDebugger&) = delete;

    bool startProbe(QString& error);
    bool continueExecution(QString& error);
    bool singleStep(QString& error);
    bool stop(QString& error);
    bool detach(QString& error);

    QString registers(QString& error) const;
    bool readProbeValue(std::uint64_t& value, QString& error) const;
    bool writeProbeValue(std::uint64_t value, QString& error);
    std::uintptr_t probeAddress() const noexcept;
    pid_t pid() const noexcept { return pid_; }
    bool isStopped() const noexcept { return stopped_; }

private:
    bool waitForStop(QString& error) const;
    pid_t pid_{-1};
    bool stopped_{false};
};
