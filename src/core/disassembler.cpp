#include "debugger/disassembler.hpp"

#include <capstone/capstone.h>

#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace debugger {
std::string to_string(Architecture architecture) {
    switch (architecture) {
    case Architecture::x86: return "x86";
    case Architecture::x86_64: return "x64";
    case Architecture::arm64: return "arm64";
    }
    return "unknown";
}

std::vector<Instruction> disassemble(std::span<const std::uint8_t> code,
                                     Architecture architecture,
                                     std::uint64_t base_address,
                                     std::size_t max_instructions) {
    if (max_instructions == 0 || code.empty()) return {};

    cs_arch arch = CS_ARCH_X86;
    cs_mode mode = CS_MODE_32;
    switch (architecture) {
    case Architecture::x86:
        arch = CS_ARCH_X86;
        mode = CS_MODE_32;
        break;
    case Architecture::x86_64:
        arch = CS_ARCH_X86;
        mode = CS_MODE_64;
        break;
    case Architecture::arm64:
        arch = CS_ARCH_ARM64;
        mode = CS_MODE_ARM;
        break;
    default:
        throw std::invalid_argument("Unsupported architecture");
    }

    csh handle{};
    if (cs_open(arch, mode, &handle) != CS_ERR_OK)
        throw std::runtime_error("Capstone could not initialize the selected architecture");

    cs_insn* decoded = nullptr;
    const auto count = cs_disasm(handle, code.data(), code.size(), base_address,
                                 max_instructions, &decoded);
    std::vector<Instruction> result;
    result.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        std::ostringstream bytes;
        bytes << std::hex << std::setfill('0');
        for (std::size_t j = 0; j < decoded[i].size; ++j) {
            if (j) bytes << ' ';
            bytes << std::setw(2) << static_cast<unsigned>(decoded[i].bytes[j]);
        }
        result.push_back({decoded[i].address, bytes.str(), decoded[i].mnemonic,
                          decoded[i].op_str});
    }
    if (decoded) cs_free(decoded, count);
    cs_close(&handle);
    return result;
}
} // namespace debugger
