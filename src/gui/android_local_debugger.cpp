#include "android_local_debugger.hpp"

#if defined(Q_OS_ANDROID) && defined(__aarch64__)
#include <elf.h>
#include <sys/ptrace.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <sys/syscall.h>
#include <signal.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <thread>
#include <chrono>

namespace {
struct AndroidArm64UserRegs {
    std::uint64_t regs[31];
    std::uint64_t sp;
    std::uint64_t pc;
    std::uint64_t pstate;
};
volatile std::uint64_t g_probe_value = 0x1122334455667788ULL;

QString systemError(const char* operation) {
    return QString("%1 : %2 (errno=%3)")
        .arg(QString::fromLatin1(operation), QString::fromLocal8Bit(std::strerror(errno)))
        .arg(errno);
}
}

AndroidLocalDebugger::~AndroidLocalDebugger() {
    if (pid_ > 0) {
        if (stopped_) (void)::ptrace(PTRACE_KILL, pid_, nullptr, nullptr);
        else (void)::kill(pid_, SIGKILL);
        int status = 0;
        while (::waitpid(pid_, &status, 0) < 0 && errno == EINTR) {}
    }
}

bool AndroidLocalDebugger::startProbe(QString& error) {
    if (pid_ > 0) {
        error = "Un processus de test est déjà actif.";
        return false;
    }
    const pid_t child = ::fork();
    if (child < 0) {
        error = systemError("fork");
        return false;
    }
    if (child == 0) {
        // After fork from the Qt process, use syscalls only: no Qt, allocator,
        // locks, logging, or C++ object destruction in the child.
        if (::ptrace(PTRACE_TRACEME, 0, nullptr, nullptr) == -1)
            ::syscall(SYS_exit, 120);
        (void)::syscall(SYS_kill, ::syscall(SYS_getpid), SIGSTOP);
        const timespec delay{1, 0};
        for (;;) (void)::syscall(SYS_nanosleep, &delay, nullptr);
    }

    pid_ = child;
    int status = 0;
    pid_t result;
    do { result = ::waitpid(pid_, &status, WUNTRACED); } while (result < 0 && errno == EINTR);
    if (result != pid_ || !WIFSTOPPED(status)) {
        error = result < 0 ? systemError("waitpid") : "Le processus enfant n'a pas atteint son arrêt initial.";
        (void)::kill(pid_, SIGKILL);
        (void)::waitpid(pid_, nullptr, 0);
        pid_ = -1;
        return false;
    }
    stopped_ = true;
    return true;
}

bool AndroidLocalDebugger::waitForStop(QString& error) const {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    int status = 0;
    while (std::chrono::steady_clock::now() < deadline) {
        const pid_t result = ::waitpid(pid_, &status, WNOHANG | WUNTRACED);
        if (result == pid_) {
            if (WIFSTOPPED(status)) return true;
            error = WIFEXITED(status)
                ? QString("Le processus s'est terminé (code %1).").arg(WEXITSTATUS(status))
                : "Le processus s'est terminé ou a été tué.";
            return false;
        }
        if (result < 0 && errno != EINTR) {
            error = systemError("waitpid");
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    error = "Délai dépassé : aucun événement d'arrêt reçu du processus.";
    return false;
}

bool AndroidLocalDebugger::continueExecution(QString& error) {
    if (pid_ <= 0 || !stopped_) { error = "Aucun processus arrêté à continuer."; return false; }
    if (::ptrace(PTRACE_CONT, pid_, nullptr, nullptr) == -1) { error = systemError("PTRACE_CONT"); return false; }
    stopped_ = false;
    return true;
}

bool AndroidLocalDebugger::singleStep(QString& error) {
    if (pid_ <= 0 || !stopped_) { error = "Le processus doit être arrêté pour avancer d'une instruction."; return false; }
    if (::ptrace(PTRACE_SINGLESTEP, pid_, nullptr, nullptr) == -1) { error = systemError("PTRACE_SINGLESTEP"); return false; }
    stopped_ = false;
    if (!waitForStop(error)) return false;
    stopped_ = true;
    return true;
}

bool AndroidLocalDebugger::stop(QString& error) {
    if (pid_ <= 0) { error = "Aucun processus actif."; return false; }
    if (stopped_) return true;
    if (::kill(pid_, SIGSTOP) == -1) { error = systemError("SIGSTOP"); return false; }
    if (!waitForStop(error)) return false;
    stopped_ = true;
    return true;
}

bool AndroidLocalDebugger::detach(QString& error) {
    if (pid_ <= 0) return true;
    if (stopped_) {
        // The backend owns a disposable test child, not an external target.
        // Terminate it on detach so no background probe is left running.
        if (::ptrace(PTRACE_DETACH, pid_, nullptr, reinterpret_cast<void*>(static_cast<std::uintptr_t>(SIGTERM))) == -1) {
            error = systemError("PTRACE_DETACH");
            return false;
        }
    } else {
        (void)::kill(pid_, SIGTERM);
    }
    int status = 0;
    while (::waitpid(pid_, &status, 0) < 0 && errno == EINTR) {}
    pid_ = -1;
    stopped_ = false;
    return true;
}

QString AndroidLocalDebugger::registers(QString& error) const {
    if (pid_ <= 0 || !stopped_) { error = "Les registres sont lisibles uniquement lorsque la cible est arrêtée."; return {}; }
    AndroidArm64UserRegs regs{};
    iovec io{&regs, sizeof(regs)};
    if (::ptrace(PTRACE_GETREGSET, pid_, reinterpret_cast<void*>(NT_PRSTATUS), &io) == -1) {
        error = systemError("PTRACE_GETREGSET");
        return {};
    }
    QString out;
    for (int i = 0; i <= 30; ++i) {
        out += QString("x%1 = 0x%2\n").arg(i, 2).arg(static_cast<qulonglong>(regs.regs[i]), 16, 16, QLatin1Char('0'));
    }
    out += QString("sp  = 0x%1\n").arg(static_cast<qulonglong>(regs.sp), 16, 16, QLatin1Char('0'));
    out += QString("pc  = 0x%1\n").arg(static_cast<qulonglong>(regs.pc), 16, 16, QLatin1Char('0'));
    out += QString("pstate = 0x%1\n").arg(static_cast<qulonglong>(regs.pstate), 16, 16, QLatin1Char('0'));
    return out;
}

bool AndroidLocalDebugger::readProbeValue(std::uint64_t& value, QString& error) const {
    if (pid_ <= 0 || !stopped_) { error = "La cible doit être arrêtée avant la lecture mémoire."; return false; }
    errno = 0;
    const long word = ::ptrace(PTRACE_PEEKDATA, pid_, const_cast<std::uint64_t*>(&g_probe_value), nullptr);
    if (word == -1 && errno != 0) { error = systemError("PTRACE_PEEKDATA"); return false; }
    value = static_cast<std::uint64_t>(static_cast<unsigned long>(word));
    return true;
}

bool AndroidLocalDebugger::writeProbeValue(std::uint64_t value, QString& error) {
    if (pid_ <= 0 || !stopped_) { error = "La cible doit être arrêtée avant l'écriture mémoire."; return false; }
    if (::ptrace(PTRACE_POKEDATA, pid_, const_cast<std::uint64_t*>(&g_probe_value), reinterpret_cast<void*>(static_cast<std::uintptr_t>(value))) == -1) {
        error = systemError("PTRACE_POKEDATA");
        return false;
    }
    std::uint64_t verified = 0;
    if (!readProbeValue(verified, error)) return false;
    if (verified != value) { error = "Échec de vérification : la valeur relue diffère de la valeur écrite."; return false; }
    return true;
}

std::uintptr_t AndroidLocalDebugger::probeAddress() const noexcept {
    return reinterpret_cast<std::uintptr_t>(&g_probe_value);
}
#else
AndroidLocalDebugger::~AndroidLocalDebugger() = default;
bool AndroidLocalDebugger::startProbe(QString& e) { e = "Le moteur natif ARM64 est disponible uniquement sur Android arm64-v8a."; return false; }
bool AndroidLocalDebugger::continueExecution(QString& e) { e = "Non pris en charge sur cette plateforme."; return false; }
bool AndroidLocalDebugger::singleStep(QString& e) { e = "Non pris en charge sur cette plateforme."; return false; }
bool AndroidLocalDebugger::stop(QString& e) { e = "Non pris en charge sur cette plateforme."; return false; }
bool AndroidLocalDebugger::detach(QString& e) { e = "Non pris en charge sur cette plateforme."; return false; }
QString AndroidLocalDebugger::registers(QString& e) const { e = "Non pris en charge sur cette plateforme."; return {}; }
bool AndroidLocalDebugger::readProbeValue(std::uint64_t&, QString& e) const { e = "Non pris en charge sur cette plateforme."; return false; }
bool AndroidLocalDebugger::writeProbeValue(std::uint64_t, QString& e) { e = "Non pris en charge sur cette plateforme."; return false; }
std::uintptr_t AndroidLocalDebugger::probeAddress() const noexcept { return 0; }
#endif
