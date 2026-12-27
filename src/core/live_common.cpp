#include "debugger/live_session.hpp"
#include "debugger/disassembler.hpp"
#include <stdexcept>

namespace debugger {
void LiveSession::requireStopped() const {
    if (state_ != State::stopped) throw std::runtime_error("Le processus n'est pas arrêté.");
}

void LiveSession::toggleBreakpoint(std::uint64_t address) {
    requireStopped();
    const auto it = breakpoints_.find(address);
    if (it == breakpoints_.end()) {
        const auto original = patch(address, 0xcc);
        breakpoints_[address] = original;
    } else {
        patch(address, it->second);
        breakpoints_.erase(it);
    }
}

void LiveSession::stepInto() {
    requireStopped();
    if (singleStep()) reason_ = "Pas à pas";
}

void LiveSession::stepOver() {
    requireStopped();
    const auto code = read(pc(), 15);
    const auto next = disassemble(code, Architecture::x86_64, pc(), 1);
    if (next.empty() || next[0].mnemonic != "call") return stepInto();
    const auto target = pc() + (next[0].bytes.size() + 1) / 3;
    if (!hasBreakpoint(target)) {
        toggleBreakpoint(target);
        temporary_ = target;
    }
    resume();
}

std::vector<std::uint8_t> LiveSession::read(std::uint64_t address, std::size_t size) const {
    requireStopped();
    auto data = readRaw(address, size);
    for (const auto& [where, original] : breakpoints_)
        if (where >= address && where - address < data.size()) data[where - address] = original;
    return data;
}

void LiveSession::write(std::uint64_t address, const std::vector<std::uint8_t>& data) {
    requireStopped();
    std::vector<std::uint64_t> armed;
    for (const auto& [where, original] : breakpoints_)
        if (where >= address && where - address < data.size()) armed.push_back(where);
    for (const auto where : armed) toggleBreakpoint(where);
    for (std::size_t i = 0; i < data.size(); ++i) patch(address + i, data[i]);
    const bool verified = readRaw(address, data.size()) == data;
    for (const auto where : armed) toggleBreakpoint(where);
    if (!verified) throw std::runtime_error("Écriture non confirmée à la relecture.");
}
} // namespace debugger
