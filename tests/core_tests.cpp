#include "debugger/binary_inspector.hpp"
#include "debugger/binary_parser.hpp"
#include "debugger/disassembler.hpp"
#include "debugger/hex_view.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void put(std::vector<std::uint8_t>& b, std::size_t o, std::uint64_t v, unsigned n) {
    if (o + n > b.size()) throw std::runtime_error("Fixture write out of bounds");
    for (unsigned i = 0; i < n; ++i) b[o + i] = static_cast<std::uint8_t>(v >> (8 * i));
}
void put_text(std::vector<std::uint8_t>& b, std::size_t o, const std::string& s) {
    if (o + s.size() > b.size()) throw std::runtime_error("Fixture text out of bounds");
    for (std::size_t i = 0; i < s.size(); ++i) b[o + i] = static_cast<std::uint8_t>(s[i]);
}
std::vector<std::uint8_t> make_elf64() {
    std::vector<std::uint8_t> b(268);
    put_text(b, 0, std::string("\\x7f" "ELF", 4));
    b[4] = 2; b[5] = 1; b[6] = 1;
    put(b, 16, 2, 2); put(b, 18, 62, 2); put(b, 20, 1, 4);
    put(b, 24, 0x401000, 8); put(b, 40, 64, 8);
    put(b, 52, 64, 2); put(b, 58, 64, 2); put(b, 60, 3, 2); put(b, 62, 1, 2);
    const std::size_t shstr = 128;
    put(b, shstr + 4, 3, 4); put(b, shstr + 24, 256, 8); put(b, shstr + 32, 7, 8);
    const std::size_t text = 192;
    put(b, text, 1, 4); put(b, text + 4, 1, 4); put(b, text + 8, 6, 8);
    put(b, text + 16, 0x401000, 8); put(b, text + 24, 264, 8); put(b, text + 32, 4, 8);
    put_text(b, 256, std::string("\\0.text\\0", 7));
    put_text(b, 264, std::string("\\x90\\xc3\\0\\0", 4));
    return b;
}
std::vector<std::uint8_t> make_pe64() {
    std::vector<std::uint8_t> b(0x204);
    put(b, 0, 0x5a4d, 2); put(b, 0x3c, 0x80, 4); put(b, 0x80, 0x4550, 4);
    put(b, 0x84, 0x8664, 2); put(b, 0x86, 1, 2); put(b, 0x94, 0xf0, 2);
    const std::size_t opt = 0x98;
    put(b, opt, 0x20b, 2); put(b, opt + 16, 0x1000, 4); put(b, opt + 24, 0x140000000ULL, 8);
    const std::size_t sec = opt + 0xf0;
    put_text(b, sec, ".text"); put(b, sec + 8, 4, 4); put(b, sec + 12, 0x1000, 4);
    put(b, sec + 16, 4, 4); put(b, sec + 20, 0x200, 4); put(b, sec + 36, 0x60000020, 4);
    put_text(b, 0x200, std::string("\x90\xc3\0\0", 4));
    return b;
}
std::vector<std::uint8_t> make_macho64() {
    std::vector<std::uint8_t> b(0x104);
    put(b, 0, 0xfeedfacf, 4); put(b, 4, 0x01000007, 4); put(b, 12, 2, 4);
    put(b, 16, 2, 4); put(b, 20, 176, 4);
    put(b, 32, 0x19, 4); put(b, 36, 152, 4); put(b, 32 + 64, 1, 4);
    const std::size_t sec = 32 + 72;
    put_text(b, sec, "__text"); put_text(b, sec + 16, "__TEXT");
    put(b, sec + 32, 0x100000100ULL, 8); put(b, sec + 40, 4, 8);
    put(b, sec + 48, 0x100, 4);
    const std::size_t main = 32 + 152;
    put(b, main, 0x80000028, 4); put(b, main + 4, 24, 4); put(b, main + 8, 0x100, 8);
    put_text(b, 0x100, std::string("\x90\xc3\0\0", 4));
    return b;
}
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
}

int main() {
    const auto path = std::filesystem::temp_directory_path() / "debugger_stone_test_elf.bin";
    try {
        {
            std::ofstream out(path, std::ios::binary);
            const unsigned char elf_signature[] = {0x7f, 'E', 'L', 'F', 0x00, 0x01};
            out.write(reinterpret_cast<const char*>(elf_signature), sizeof(elf_signature));
        }
        const auto info = debugger::inspect_binary(path);
        require(info.format == debugger::BinaryFormat::elf, "ELF detection failed");
        require(info.file_size == 6, "File size check failed");
        require(debugger::make_hex_dump(path, 6).find("7f 45 4c 46") != std::string::npos, "Hex dump check failed");

        const std::array<std::uint8_t, 6> x64_code{0x55, 0x48, 0x89, 0xe5, 0x90, 0xc3};
        const auto decoded = debugger::disassemble(x64_code, debugger::Architecture::x86_64, 0x1000);
        require(decoded.size() == 4 && decoded[0].mnemonic == "push" && decoded[0].address == 0x1000 &&
                decoded[1].mnemonic == "mov", "x64 decoding test failed");
        const std::array<std::uint8_t, 4> arm64_code{0x1f, 0x20, 0x03, 0xd5};
        const auto arm_decoded = debugger::disassemble(arm64_code, debugger::Architecture::arm64);
        require(!arm_decoded.empty() && arm_decoded[0].mnemonic == "nop", "ARM64 NOP decoding test failed");

        const auto elf = debugger::parse_binary(make_elf64());
        require(elf.format == debugger::BinaryFormat::elf && elf.architecture == debugger::Architecture::x86_64,
                "ELF64 format/architecture parsing failed");
        require(elf.entry_point == 0x401000 && elf.entry_point_mapped && elf.entry_file_offset == 208,
                "ELF64 entry point mapping failed");
        require(elf.sections.size() == 1 && elf.sections[0].name == ".text" && elf.sections[0].executable,
                "ELF64 executable section parsing failed");

        const auto pe = debugger::parse_binary(make_pe64());
        require(pe.format == debugger::BinaryFormat::pe && pe.architecture == debugger::Architecture::x86_64,
                "PE32+ format/architecture parsing failed");
        require(pe.entry_point == 0x140001000ULL && pe.entry_point_mapped && pe.entry_file_offset == 0x200,
                "PE32+ entry point mapping failed");
        require(pe.sections.size() == 1 && pe.sections[0].name == ".text", "PE32+ section parsing failed");

        const auto macho = debugger::parse_binary(make_macho64());
        require(macho.format == debugger::BinaryFormat::macho && macho.architecture == debugger::Architecture::x86_64,
                "Mach-O64 format/architecture parsing failed");
        require(macho.entry_point_mapped && macho.entry_file_offset == 0x100 &&
                macho.entry_point == 0x100000100ULL, "Mach-O entry point mapping failed");
        require(macho.sections.size() == 1 && macho.sections[0].name == "__TEXT,__text",
                "Mach-O executable section parsing failed");

        const std::vector<std::uint8_t> truncated_elf{0x7f, 'E', 'L', 'F', 2, 1, 1};
        bool rejected = false;
        try { (void)debugger::parse_binary(truncated_elf); } catch (const std::runtime_error&) { rejected = true; }
        require(rejected, "Truncated ELF parser test failed");
        const std::vector<std::uint8_t> unknown{0x01, 0x02, 0x03, 0x04};
        rejected = false;
        try { (void)debugger::parse_binary(unknown); } catch (const std::runtime_error&) { rejected = true; }
        require(rejected, "Unknown binary format rejection failed");

        std::filesystem::remove(path);
        std::cout << "All core tests passed.\n";
        return 0;
    } catch (const std::exception& e) {
        std::filesystem::remove(path);
        std::cerr << e.what() << '\n';
        return 1;
    }
}
