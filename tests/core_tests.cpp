#include "debugger/binary_inspector.hpp"\n#include "debugger/binary_parser.hpp"
#include "debugger/disassembler.hpp"
#include "debugger/hex_view.hpp"
#include <algorithm>\n#include <array>\n#include <vector>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
int main() {
    const auto path = std::filesystem::temp_directory_path() / "debugger_stone_test_elf.bin";
    try {
        { std::ofstream out(path, std::ios::binary); const unsigned char elf[] = {0x7f, 'E', 'L', 'F', 0x00, 0x01}; out.write(reinterpret_cast<const char*>(elf), sizeof(elf)); }
        const auto info = debugger::inspect_binary(path);
        if (info.format != debugger::BinaryFormat::elf) throw std::runtime_error("ELF detection failed");
        if (info.file_size != 6) throw std::runtime_error("File size check failed");
        const auto dump = debugger::make_hex_dump(path, 6);
        if (dump.find("7f 45 4c 46") == std::string::npos) throw std::runtime_error("Hex dump check failed");
        const std::array<std::uint8_t, 6> x64_code{0x55, 0x48, 0x89, 0xe5, 0x90, 0xc3};
        const auto decoded = debugger::disassemble(x64_code, debugger::Architecture::x86_64, 0x1000);
        if (decoded.size() != 4 || decoded[0].mnemonic != "push" || decoded[0].address != 0x1000 || decoded[1].mnemonic != "mov") throw std::runtime_error("x64 decoding test failed");
        const std::array<std::uint8_t, 4> arm64_code{0x1f, 0x20, 0x03, 0xd5};
        const auto arm_decoded = debugger::disassemble(arm64_code, debugger::Architecture::arm64);
        if (arm_decoded.empty() || arm_decoded[0].mnemonic != "nop") throw std::runtime_error("ARM64 NOP decoding test failed");
        std::filesystem::remove(path);
        std::vector<std::uint8_t> truncated{0x7f,'E','L','F',2,1,1};
        bool parserRejected=false;
        try { (void)debugger::parse_binary(truncated); } catch (const std::runtime_error&) { parserRejected=true; }
        if (!parserRejected) throw std::runtime_error("Truncated ELF parser test failed");
        std::cout << "All core tests passed.\n";
        return 0;
    } catch (const std::exception& e) { std::filesystem::remove(path); std::cerr << e.what() << '\n'; return 1; }
}