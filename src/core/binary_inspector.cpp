#include "debugger/binary_inspector.hpp"

#include <array>
#include <fstream>
#include <stdexcept>

namespace debugger {
std::string to_string(BinaryFormat format) {
    switch (format) {
    case BinaryFormat::pe: return "PE";
    case BinaryFormat::elf: return "ELF";
    case BinaryFormat::macho: return "Mach-O";
    case BinaryFormat::apk: return "APK";
    default: return "Unknown";
    }
}

BinaryInfo inspect_binary(const std::filesystem::path& path) {
    BinaryInfo info;
    std::error_code ec;
    info.file_size = std::filesystem::file_size(path, ec);
    if (ec) throw std::runtime_error("Cannot read file size: " + ec.message());

    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open file: " + path.string());

    std::array<unsigned char, 4> b{};
    input.read(reinterpret_cast<char*>(b.data()), static_cast<std::streamsize>(b.size()));
    const auto count = input.gcount();

    if (count >= 2 && b[0] == 'M' && b[1] == 'Z') {
        info.format = BinaryFormat::pe;
        info.description = "Windows Portable Executable (PE) signature";
    } else if (count == 4 && b[0] == 0x7f && b[1] == 'E' && b[2] == 'L' && b[3] == 'F') {
        info.format = BinaryFormat::elf;
        info.description = "Executable and Linkable Format (ELF)";
    } else if (count == 4 &&
        ((b[0] == 0xfe && b[1] == 0xed && b[2] == 0xfa && (b[3] == 0xce || b[3] == 0xcf)) ||
         (b[0] == 0xce && b[1] == 0xfa && b[2] == 0xed && (b[3] == 0xfe || b[3] == 0xcf)) ||
         (b[0] == 0xca && b[1] == 0xfe && b[2] == 0xba && b[3] == 0xbe) ||
         (b[0] == 0xbe && b[1] == 0xba && b[2] == 0xfe && b[3] == 0xca))) {
        info.format = BinaryFormat::macho;
        info.description = "Mach object / universal binary signature";
    } else if (count == 4 && b[0] == 'P' && b[1] == 'K' &&
               (b[2] == 0x03 || b[2] == 0x05 || b[2] == 0x07)) {
        info.format = BinaryFormat::apk;
        info.description = "ZIP archive signature (possible Android APK)";
    }
    return info;
}
} // namespace debugger
