#include "debugger/binary_inspector.hpp"
#include "debugger/hex_view.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

int main() {
    const auto path = std::filesystem::temp_directory_path() / "debugger_stone_test_elf.bin";
    try {
        {
            std::ofstream out(path, std::ios::binary);
            const unsigned char elf[] = {0x7f, 'E', 'L', 'F', 0x00, 0x01};
            out.write(reinterpret_cast<const char*>(elf), sizeof(elf));
        }
        const auto info = debugger::inspect_binary(path);
        if (info.format != debugger::BinaryFormat::elf) throw std::runtime_error("ELF detection failed");
        if (info.file_size != 6) throw std::runtime_error("File size check failed");
        const auto dump = debugger::make_hex_dump(path, 6);
        if (dump.find("7f 45 4c 46") == std::string::npos)
            throw std::runtime_error("Hex dump check failed");
        std::filesystem::remove(path);
        std::cout << "All core tests passed.\n";
        return 0;
    } catch (const std::exception& e) {
        std::filesystem::remove(path);
        std::cerr << e.what() << '\n';
        return 1;
    }
}
