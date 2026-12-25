#pragma once
#include "debugger/binary_inspector.hpp"
#include "debugger/disassembler.hpp"
#include <cstdint>
#include <span>
#include <string>
#include <vector>
namespace debugger {
struct ExecutableSection { std::string name; std::uint64_t file_offset{}, file_size{}, virtual_address{}; bool executable{}; };
struct ParsedBinary { BinaryFormat format{BinaryFormat::unknown}; Architecture architecture{Architecture::x86_64}; bool architecture_known{}; std::uint64_t entry_point{}, entry_file_offset{}; bool entry_point_mapped{}; std::vector<ExecutableSection> sections; };
ParsedBinary parse_binary(std::span<const std::uint8_t> bytes);
}