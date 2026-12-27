#pragma once
// Live debugging of one x86-64 process: Linux (ptrace) or Windows (Debug API).
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace debugger {
struct Register { std::string name; std::uint64_t value; };
enum class State { none, stopped, running, exited };

class LiveSession {
public:
    LiveSession() = default;
    LiveSession(const LiveSession&) = delete;
    LiveSession& operator=(const LiveSession&) = delete;
    ~LiveSession() { kill(); }

    void launch(const std::string& path, const std::vector<std::string>& args = {});
    void kill();
    void toggleBreakpoint(std::uint64_t address);
    bool hasBreakpoint(std::uint64_t address) const { return breakpoints_.count(address) != 0; }
    void stepInto();
    void stepOver();
    void resume();
    void pause();
    bool poll();
    void wait();

    State state() const { return state_; }
    std::uint64_t pc() const;
    std::uint64_t sp() const;
    std::vector<Register> registers() const;
    std::vector<std::uint8_t> read(std::uint64_t address, std::size_t size) const;
    void write(std::uint64_t address, const std::vector<std::uint8_t>& data);
    const std::string& reason() const { return reason_; }

private:
    void requireStopped() const;
    std::uint8_t patch(std::uint64_t address, std::uint8_t byte);
    std::vector<std::uint8_t> readRaw(std::uint64_t address, std::size_t size) const;
    bool singleStep();
#ifdef _WIN32
    bool next(unsigned timeoutMs);
    void proceed(unsigned status);
    void* process_{nullptr};
    void* thread_{nullptr};
    std::map<unsigned long, void*> threads_;
    unsigned long pid_{0}, tid_{0};
    std::uint64_t entry_{0};
    unsigned continue_{0};
    bool stepped_{false};
#else
    void handle(int status);
    int pid_{-1};
    int signal_{0};
#endif
    State state_{State::none};
    std::map<std::uint64_t, std::uint8_t> breakpoints_;
    std::uint64_t temporary_{0};
    std::string reason_;
};
} // namespace debugger
