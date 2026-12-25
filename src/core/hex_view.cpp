#include "debugger/hex_view.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace debugger {
std::string make_hex_dump(const std::filesystem::path& path,
                          std::size_t max_bytes,
                          std::size_t bytes_per_row) {
    if (bytes_per_row == 0 || bytes_per_row > 256)
        throw std::invalid_argument("bytes_per_row must be between 1 and 256");
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open file: " + path.string());

    std::vector<unsigned char> bytes(max_bytes);
    input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    bytes.resize(static_cast<std::size_t>(input.gcount()));

    std::ostringstream out;
    for (std::size_t i = 0; i < bytes.size(); i += bytes_per_row) {
        out << std::hex << std::setfill('0') << std::setw(8) << i << "  ";
        const auto end = std::min(i + bytes_per_row, bytes.size());
        for (std::size_t j = i; j < i + bytes_per_row; ++j) {
            if (j < end) out << std::setw(2) << static_cast<unsigned>(bytes[j]) << ' ';
            else out << "   ";
        }
        out << " |";
        for (std::size_t j = i; j < end; ++j) {
            const unsigned char c = bytes[j];
            out << (std::isprint(c) ? static_cast<char>(c) : '.');
        }
        out << "|\n";
    }
    return out.str();
}
} // namespace debugger
