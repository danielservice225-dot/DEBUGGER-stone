#include "debugger/live_session.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdexcept>

namespace debugger {
namespace {
void check(BOOL ok, const char* what) {
    if (!ok) throw std::runtime_error(std::string(what) + " : erreur Windows " + std::to_string(GetLastError()));
}
std::wstring wide(const std::string& text) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    check(n > 0, "Conversion UTF-8");
    std::wstring out(n, L'\0');
    check(MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, out.data(), n), "Conversion UTF-8");
    out.pop_back();
    return out;
}
CONTEXT contextOf(void* thread) {
    CONTEXT c{};
    c.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
    check(GetThreadContext(thread, &c), "GetThreadContext");
    return c;
}
void closeFile(HANDLE file) { if (file && file != INVALID_HANDLE_VALUE) CloseHandle(file); }
std::uint64_t imageEntry(HANDLE process, void* imageBase) {
    IMAGE_DOS_HEADER dos{};
    SIZE_T got = 0;
    if (!ReadProcessMemory(process, imageBase, &dos, sizeof dos, &got) || got != sizeof dos ||
        dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew <= 0) return 0;
    IMAGE_NT_HEADERS64 nt{};
    auto* header = static_cast<unsigned char*>(imageBase) + dos.e_lfanew;
    if (!ReadProcessMemory(process, header, &nt, sizeof nt, &got) || got != sizeof nt ||
        nt.Signature != IMAGE_NT_SIGNATURE || nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
        nt.OptionalHeader.AddressOfEntryPoint == 0) return 0;
    return reinterpret_cast<std::uint64_t>(imageBase) + nt.OptionalHeader.AddressOfEntryPoint;
}
}

void LiveSession::launch(const std::string& path, const std::vector<std::string>& args) {
    kill();
    std::wstring line = L"\"" + wide(path) + L"\"";
    for (const auto& a : args) line += L" \"" + wide(a) + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    auto app = wide(path);
    check(CreateProcessW(app.c_str(), line.data(), nullptr, nullptr, FALSE,
                         DEBUG_ONLY_THIS_PROCESS | CREATE_NEW_CONSOLE, nullptr, nullptr, &si, &pi),
          "Lancement");
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    pid_ = pi.dwProcessId;
    state_ = State::running;

    BOOL wow = FALSE;
    wait();
    if (state_ != State::stopped) throw std::runtime_error("Le programme s'est arrêté au démarrage.");
    if (IsWow64Process(process_, &wow) && wow) {
        kill();
        throw std::runtime_error("Les programmes 32 bits ne sont pas encore pris en charge.");
    }
    if (!entry_) { kill(); throw std::runtime_error("Point d'entrée PE Windows introuvable ou invalide."); }
    toggleBreakpoint(entry_);
    temporary_ = entry_;
    resume();
    wait();
    if (state_ == State::stopped)
        reason_ = pc() == entry_ ? "Arrêt au point d'entrée" : "Arrêt, point d'entrée non confirmé";
}

void LiveSession::kill() {
    if (pid_ && (state_ == State::stopped || state_ == State::running)) {
        if (process_) TerminateProcess(process_, 1);
        if (state_ == State::stopped) ContinueDebugEvent(pid_, tid_, DBG_CONTINUE);
        DEBUG_EVENT e{};
        while (WaitForDebugEvent(&e, 2000)) {
            if (e.dwDebugEventCode == CREATE_PROCESS_DEBUG_EVENT) {
                closeFile(e.u.CreateProcessInfo.hFile);
                closeFile(e.u.CreateProcessInfo.hThread);
                closeFile(e.u.CreateProcessInfo.hProcess);
            } else if (e.dwDebugEventCode == CREATE_THREAD_DEBUG_EVENT) {
                closeFile(e.u.CreateThread.hThread);
            } else if (e.dwDebugEventCode == EXIT_THREAD_DEBUG_EVENT) {
                if (auto it = threads_.find(e.dwThreadId); it != threads_.end()) {
                    closeFile(static_cast<HANDLE>(it->second));
                    threads_.erase(it);
                }
            } else if (e.dwDebugEventCode == LOAD_DLL_DEBUG_EVENT) {
                closeFile(e.u.LoadDll.hFile);
            }
            ContinueDebugEvent(e.dwProcessId, e.dwThreadId, DBG_CONTINUE);
            if (e.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT) break;
        }
    }
    for (auto& [id, handle] : threads_) closeFile(static_cast<HANDLE>(handle));
    closeFile(static_cast<HANDLE>(process_));
    process_ = thread_ = nullptr;
    threads_.clear();
    pid_ = tid_ = 0;
    temporary_ = 0;
    stepped_ = false;
    breakpoints_.clear();
    state_ = State::none;
}

void LiveSession::proceed(unsigned status) {
    check(ContinueDebugEvent(pid_, tid_, status), "ContinueDebugEvent");
}

bool LiveSession::next(unsigned timeoutMs) {
    DEBUG_EVENT e{};
    if (!WaitForDebugEvent(&e, timeoutMs)) return false;
    tid_ = e.dwThreadId;
    DWORD status = DBG_CONTINUE;
    switch (e.dwDebugEventCode) {
    case CREATE_PROCESS_DEBUG_EVENT:
        process_ = e.u.CreateProcessInfo.hProcess;
        threads_[tid_] = e.u.CreateProcessInfo.hThread;
        entry_ = imageEntry(process_, e.u.CreateProcessInfo.lpBaseOfImage);
        closeFile(e.u.CreateProcessInfo.hFile);
        break;
    case CREATE_THREAD_DEBUG_EVENT: threads_[tid_] = e.u.CreateThread.hThread; break;
    case EXIT_THREAD_DEBUG_EVENT:
        if (auto it = threads_.find(tid_); it != threads_.end()) {
            if (it->second == thread_) thread_ = nullptr;
            closeFile(static_cast<HANDLE>(it->second));
            threads_.erase(it);
        }
        break;
    case LOAD_DLL_DEBUG_EVENT: closeFile(e.u.LoadDll.hFile); break;
    case EXIT_PROCESS_DEBUG_EVENT:
        reason_ = "Terminé, code " + std::to_string(e.u.ExitProcess.dwExitCode);
        proceed(DBG_CONTINUE);
        for (auto& [id, handle] : threads_) closeFile(static_cast<HANDLE>(handle));
        threads_.clear();
        closeFile(static_cast<HANDLE>(process_));
        process_ = thread_ = nullptr;
        breakpoints_.clear();
        temporary_ = 0;
        pid_ = 0;
        state_ = State::exited;
        return true;
    case EXCEPTION_DEBUG_EVENT: {
        thread_ = threads_[tid_];
        const auto& record = e.u.Exception.ExceptionRecord;
        const auto address = reinterpret_cast<std::uint64_t>(record.ExceptionAddress);
        state_ = State::stopped;
        continue_ = DBG_CONTINUE;
        if (record.ExceptionCode == EXCEPTION_SINGLE_STEP) {
            stepped_ = true;
            reason_ = "Pas à pas";
        } else if (record.ExceptionCode == EXCEPTION_BREAKPOINT) {
            reason_ = "Arrêt (int3)";
            if (hasBreakpoint(address)) {
                auto c = contextOf(thread_);
                c.Rip = address;
                check(SetThreadContext(thread_, &c), "SetThreadContext");
                reason_ = "Point d'arrêt atteint";
            }
        } else {
            continue_ = DBG_EXCEPTION_NOT_HANDLED;
            reason_ = "Exception " + std::to_string(record.ExceptionCode);
        }
        if (temporary_ && !stepped_) {
            const auto where = temporary_;
            temporary_ = 0;
            if (hasBreakpoint(where)) toggleBreakpoint(where);
        }
        return true;
    }
    default: break;
    }
    proceed(status);
    return false;
}

std::uint8_t LiveSession::patch(std::uint64_t address, std::uint8_t byte) {
    auto* where = reinterpret_cast<void*>(address);
    std::uint8_t old = 0;
    DWORD protection = 0, ignored = 0;
    check(ReadProcessMemory(process_, where, &old, 1, nullptr), "Lecture mémoire");
    check(VirtualProtectEx(process_, where, 1, PAGE_EXECUTE_READWRITE, &protection), "VirtualProtectEx");
    const BOOL written = WriteProcessMemory(process_, where, &byte, 1, nullptr);
    VirtualProtectEx(process_, where, 1, protection, &ignored);
    check(written, "Écriture mémoire");
    FlushInstructionCache(process_, where, 1);
    return old;
}

bool LiveSession::singleStep() {
    const auto address = pc();
    const bool lifted = hasBreakpoint(address);
    if (lifted) patch(address, breakpoints_[address]);
    auto c = contextOf(thread_);
    c.EFlags |= 0x100;
    check(SetThreadContext(thread_, &c), "SetThreadContext");
    stepped_ = false;
    state_ = State::running;
    proceed(continue_);
    wait();
    if (state_ != State::stopped) return false;
    if (lifted) patch(address, 0xcc);
    const bool done = stepped_;
    stepped_ = false;
    return done;
}

void LiveSession::resume() {
    requireStopped();
    if (hasBreakpoint(pc()) && !singleStep()) return;
    state_ = State::running;
    reason_ = "En cours d'exécution";
    proceed(continue_);
}

void LiveSession::pause() {
    if (state_ == State::running) DebugBreakProcess(process_);
}

bool LiveSession::poll() {
    for (int i = 0; i < 64 && state_ == State::running; ++i)
        if (next(0)) return true;
    return false;
}

void LiveSession::wait() {
    while (state_ == State::running && !next(100)) {}
}

std::uint64_t LiveSession::pc() const { requireStopped(); return contextOf(thread_).Rip; }
std::uint64_t LiveSession::sp() const { requireStopped(); return contextOf(thread_).Rsp; }

std::vector<Register> LiveSession::registers() const {
    requireStopped();
    const auto r = contextOf(thread_);
    return {{"RAX", r.Rax}, {"RBX", r.Rbx}, {"RCX", r.Rcx}, {"RDX", r.Rdx}, {"RBP", r.Rbp},
            {"RSP", r.Rsp}, {"RSI", r.Rsi}, {"RDI", r.Rdi}, {"R8", r.R8}, {"R9", r.R9},
            {"R10", r.R10}, {"R11", r.R11}, {"R12", r.R12}, {"R13", r.R13}, {"R14", r.R14},
            {"R15", r.R15}, {"RIP", r.Rip}, {"RFLAGS", r.EFlags}};
}

std::vector<std::uint8_t> LiveSession::readRaw(std::uint64_t address, std::size_t size) const {
    std::vector<std::uint8_t> data(size);
    SIZE_T got = 0;
    while (size && !ReadProcessMemory(process_, reinterpret_cast<void*>(address), data.data(), size, &got))
        size /= 2;
    data.resize(size ? got : 0);
    return data;
}
} // namespace debugger
