#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

namespace debugger {
// Returns a bounded, read-only hexadecimal view of a file.
std::string make_hex_dump(const std::filesystem::path& path,
                          std::size_t max_bytes = 512,
                          std::size_t bytes_per_row = 16);
} // namespace debugger
