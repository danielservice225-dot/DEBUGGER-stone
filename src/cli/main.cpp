#include "debugger/binary_inspector.hpp"
#include "debugger/disassembler.hpp"
#include "debugger/hex_view.hpp"
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
debugger::Architecture parse_architecture(const std::string& value) {
    if (value == "x86") return debugger::Architecture::x86;
    if (value == "x64" || value == "x86_64") return debugger::Architecture::x86_64;
    if (value == "arm64") return debugger::Architecture::arm64;
    throw std::invalid_argument("Architecture must be x86, x64 or arm64");
}
int run_disassembly(const std::filesystem::path& path, const std::string& arch_name) {
    constexpr std::size_t max_bytes = 4096;
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open file: " + path.string());
    std::vector<std::uint8_t> bytes(max_bytes);
    input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    bytes.resize(static_cast<std::size_t>(input.gcount()));
    const auto architecture = parse_architecture(arch_name);
    const auto instructions = debugger::disassemble(bytes, architecture, 0, 256);
    std::cout << "Disassembly (" << debugger::to_string(architecture) << ") - first " << max_bytes << " bytes maximum\n";
    if (instructions.empty()) {
        std::cout << "No instruction decoded. Check the architecture and input offset.\n";
        return 0;
    }
    for (const auto& instruction : instructions) {
        std::cout << std::hex << instruction.address << "  " << instruction.bytes << "\t" << instruction.mnemonic;
        if (!instruction.operands.empty()) std::cout << " " << instruction.operands;
        std::cout << "\n";
    }
    return 0;
}
}
int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "Usage:\n  debugger-cli <file> [--hex]\n  debugger-cli <file> --disasm <x86|x64|arm64>\n";
        return 2;
    }
    try {
        const std::filesystem::path path(argv[1]);
        if (argc >= 3 && std::string(argv[2]) == "--disasm") {
            if (argc != 4) throw std::invalid_argument("--disasm requires an architecture");
            return run_disassembly(path, argv[3]);
        }
        const auto info = debugger::inspect_binary(path);
        std::cout << "File: " << path.string() << "\nSize: " << info.file_size << " bytes\nFormat: " << debugger::to_string(info.format) << "\nDetails: " << info.description << "\n";
        if (argc >= 3 && std::string(argv[2]) == "--hex") std::cout << "\n" << debugger::make_hex_dump(path);
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }
    return 0;
}