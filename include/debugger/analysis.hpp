#pragma once
// Static analysis tools: strings, byte patterns, functions and code references.
#include "debugger/binary_parser.hpp"
#include <string>

namespace debugger {
struct Match { std::uint64_t where{}; std::string text; };

// `where` is a file offset.
std::vector<Match> find_strings(std::span<const std::uint8_t> bytes, std::size_t minimum = 5, std::size_t limit = 2000);
// Pattern such as "48 8B ?? C3"; `where` is a file offset. Throws if the pattern is invalid.
std::vector<Match> find_pattern(std::span<const std::uint8_t> bytes, const std::string& pattern, std::size_t limit = 500);
// Direct call targets; `where` is a virtual address.
std::vector<Match> find_functions(std::span<const std::uint8_t> bytes, const ParsedBinary& binary, Architecture arch);
// Instructions that jump to, call or address `target`; `where` is a virtual address.
std::vector<Match> find_references(std::span<const std::uint8_t> bytes, const ParsedBinary& binary,
                                   Architecture arch, std::uint64_t target);
} // namespace debugger
