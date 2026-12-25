#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace debugger {
enum class BinaryFormat { unknown, pe, elf, macho, apk };

struct BinaryInfo {
    BinaryFormat format{BinaryFormat::unknown};
    std::string description{"Unknown format"};
    std::uint64_t file_size{0};
};

BinaryInfo inspect_binary(const std::filesystem::path& path);
std::string to_string(BinaryFormat format);
} // namespace debugger
