#include "debugger/binary_inspector.hpp"
#include "debugger/hex_view.hpp"

#include <iostream>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "Usage: debugger-cli <file> [--hex]\n";
        return 2;
    }
    try {
        const std::filesystem::path path(argv[1]);
        const auto info = debugger::inspect_binary(path);
        std::cout << "File: " << path.string() << "\n"
                  << "Size: " << info.file_size << " bytes\n"
                  << "Format: " << debugger::to_string(info.format) << "\n"
                  << "Details: " << info.description << "\n";
        if (argc >= 3 && std::string(argv[2]) == "--hex")
            std::cout << "\n" << debugger::make_hex_dump(path);
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
