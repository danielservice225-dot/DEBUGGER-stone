#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace debugger {
enum class Architecture { x86, x86_64, arm64 };

struct Instruction {
    std::uint64_t address{0};
    std::string bytes;
    std::string mnemonic;
    std::string operands;
};

std::string to_string(Architecture architecture);

// Disassembles an explicitly selected architecture. The input is never modified.
// The caller is responsible for choosing the correct architecture and base address.
std::vector<Instruction> disassemble(std::span<const std::uint8_t> code,
                                     Architecture architecture,
                                     std::uint64_t base_address = 0,
                                     std::size_t max_instructions = 256);
} // namespace debugger
