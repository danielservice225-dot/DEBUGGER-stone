#include "debugger/live_session.hpp"

#include <cerrno>
#include <csignal>
#include <cstring>
#include <elf.h>
#include <fcntl.h>
#include <fstream>
#include <stdexcept>
#include <sys/ptrace.h>
#include <sys/user.h>
#include <sys/wait.h>
#include <unistd.h>

namespace debugger {
namespace {
void check(long result, const char* what) {
    if (result == -1) throw std::runtime_error(std::string(what) + ": " + std::strerror(errno));
}
user_regs_struct regsOf(int pid) {
    user_regs_struct r{};
    check(ptrace(PTRACE_GETREGS, pid, nullptr, &r), "PTRACE_GETREGS");
    return r;
}
}

void LiveSession::launch(const std::string& path, const std::vector<std::string>& args) {
    kill();
    std::vector<char*> argv{const_cast<char*>(path.c_str())};
    for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    pid_ = fork();
    check(pid_, "fork");
    if (pid_ == 0) {
        if (ptrace(PTRACE_TRACEME, 0, nullptr, nullptr) == -1) _exit(126);
        execv(path.c_str(), argv.data());
        _exit(127);
    }
    int status = 0;
    check(waitpid(pid_, &status, 0), "waitpid");
    if (!WIFSTOPPED(status)) {
        pid_ = -1;
        throw std::runtime_error("Lancement impossible (droits d'exécution ?)");
    }
    check(ptrace(PTRACE_SETOPTIONS, pid_, nullptr, PTRACE_O_EXITKILL), "PTRACE_SETOPTIONS");
    state_ = State::stopped;
    reason_ = "Processus lancé";

    std::ifstream auxv("/proc/" + std::to_string(pid_) + "/auxv", std::ios::binary);
    Elf64_auxv_t item{};
    std::uint64_t found = 0;
    while (auxv.read(reinterpret_cast<char*>(&item), sizeof item)) {
        if (item.a_type != AT_ENTRY) continue;
        const std::uint64_t entry = item.a_un.a_val;
        found = entry;
        if (entry == pc()) break;
        toggleBreakpoint(entry);
        temporary_ = entry;
        resume();
        wait();
        break;
    }
    if (state_ == State::stopped)
        reason_ = found && pc() == found ? "Arrêt au point d'entrée" : "Arrêt, point d'entrée non confirmé";
}

void LiveSession::kill() {
    if (pid_ > 0) {
        ::kill(pid_, SIGKILL);
        int status = 0;
        while (waitpid(pid_, &status, 0) > 0 && !WIFEXITED(status) && !WIFSIGNALED(status)) {}
    }
    pid_ = -1;
    signal_ = 0;
    temporary_ = 0;
    breakpoints_.clear();
    state_ = State::none;
}

std::uint8_t LiveSession::patch(std::uint64_t address, std::uint8_t byte) {
    errno = 0;
    const long word = ptrace(PTRACE_PEEKTEXT, pid_, address, nullptr);
    if (errno) check(-1, "PTRACE_PEEKTEXT");
    check(ptrace(PTRACE_POKETEXT, pid_, address, (word & ~0xffL) | byte), "PTRACE_POKETEXT");
    return static_cast<std::uint8_t>(word & 0xff);
}

bool LiveSession::singleStep() {
    const auto address = pc();
    const auto it = breakpoints_.find(address);
    if (it != breakpoints_.end()) patch(address, it->second);
    check(ptrace(PTRACE_SINGLESTEP, pid_, nullptr, signal_), "PTRACE_SINGLESTEP");
    int status = 0;
    check(waitpid(pid_, &status, 0), "waitpid");
    signal_ = 0;
    if (!WIFSTOPPED(status)) {
        handle(status);
        return false;
    }
    if (it != breakpoints_.end()) patch(address, 0xcc);
    if (WSTOPSIG(status) != SIGTRAP) {
        handle(status);
        return false;
    }
    return true;
}

void LiveSession::resume() {
    requireStopped();
    if (hasBreakpoint(pc()) && !singleStep()) return;
    check(ptrace(PTRACE_CONT, pid_, nullptr, signal_), "PTRACE_CONT");
    signal_ = 0;
    state_ = State::running;
    reason_ = "En cours d'exécution";
}

void LiveSession::pause() {
    if (state_ == State::running) ::kill(pid_, SIGSTOP);
}

bool LiveSession::poll() {
    if (state_ != State::running) return false;
    int status = 0;
    if (waitpid(pid_, &status, WNOHANG) <= 0) return false;
    handle(status);
    return true;
}

void LiveSession::wait() {
    if (state_ != State::running) return;
    int status = 0;
    check(waitpid(pid_, &status, 0), "waitpid");
    handle(status);
}

void LiveSession::handle(int status) {
    if (WIFEXITED(status) || WIFSIGNALED(status)) {
        reason_ = WIFEXITED(status) ? "Terminé, code " + std::to_string(WEXITSTATUS(status))
                                    : "Tué par le signal " + std::to_string(WTERMSIG(status));
        pid_ = -1;
        breakpoints_.clear();
        temporary_ = 0;
        state_ = State::exited;
        return;
    }
    state_ = State::stopped;
    const int signal = WSTOPSIG(status);
    reason_ = "Arrêt sur le signal " + std::to_string(signal);
    if (signal == SIGTRAP) {
        siginfo_t info{};
        ptrace(PTRACE_GETSIGINFO, pid_, nullptr, &info);
        auto r = regsOf(pid_);
        if ((info.si_code == SI_KERNEL || info.si_code == TRAP_BRKPT) && hasBreakpoint(r.rip - 1)) {
            --r.rip;
            check(ptrace(PTRACE_SETREGS, pid_, nullptr, &r), "PTRACE_SETREGS");
            reason_ = "Point d'arrêt atteint";
        }
    } else if (signal != SIGSTOP) {
        signal_ = signal;
    }
    if (temporary_) {
        const auto address = temporary_;
        temporary_ = 0;
        if (hasBreakpoint(address)) toggleBreakpoint(address);
    }
}

std::uint64_t LiveSession::pc() const { requireStopped(); return regsOf(pid_).rip; }
std::uint64_t LiveSession::sp() const { requireStopped(); return regsOf(pid_).rsp; }

std::vector<Register> LiveSession::registers() const {
    requireStopped();
    const auto r = regsOf(pid_);
    return {{"RAX", r.rax}, {"RBX", r.rbx}, {"RCX", r.rcx}, {"RDX", r.rdx}, {"RBP", r.rbp},
            {"RSP", r.rsp}, {"RSI", r.rsi}, {"RDI", r.rdi}, {"R8", r.r8}, {"R9", r.r9},
            {"R10", r.r10}, {"R11", r.r11}, {"R12", r.r12}, {"R13", r.r13}, {"R14", r.r14},
            {"R15", r.r15}, {"RIP", r.rip}, {"RFLAGS", r.eflags}};
}

std::vector<std::uint8_t> LiveSession::readRaw(std::uint64_t address, std::size_t size) const {
    std::vector<std::uint8_t> data(size);
    const int fd = open(("/proc/" + std::to_string(pid_) + "/mem").c_str(), O_RDONLY);
    check(fd, "open mem");
    const auto got = pread(fd, data.data(), size, static_cast<off_t>(address));
    close(fd);
    data.resize(got > 0 ? static_cast<std::size_t>(got) : 0);
    return data;
}
} // namespace debugger
