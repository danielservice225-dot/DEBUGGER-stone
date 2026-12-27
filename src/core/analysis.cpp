#include "debugger/analysis.hpp"

#include <algorithm>
#include <cstdlib>
#include <set>
#include <sstream>
#include <stdexcept>

namespace debugger {
namespace {
template <class Visit>
void forEachInstruction(std::span<const std::uint8_t> bytes, const ParsedBinary& binary,
                        Architecture arch, Visit visit) {
    for (const auto& s : binary.sections) {
        if (s.file_offset > bytes.size() || s.file_size > bytes.size() - s.file_offset) continue;
        const auto length = std::min<std::uint64_t>(s.file_size, 4 * 1024 * 1024);
        for (const auto& in : disassemble(bytes.subspan(s.file_offset, length), arch, s.virtual_address, 200000))
            visit(in);
    }
}
// Target of a direct branch ("call 0x1000") or of an x86 RIP-relative operand.
bool targetOf(const Instruction& in, std::uint64_t& target) {
    const auto& op = in.operands;
    const bool branch = in.mnemonic == "call" || (!in.mnemonic.empty() && in.mnemonic[0] == 'j') || in.mnemonic == "bl" ||
                        in.mnemonic == "b" || in.mnemonic.rfind("b.", 0) == 0;
    const std::size_t skip = !op.empty() && op[0] == '#' ? 1 : 0;
    if (branch && op.compare(skip, 2, "0x") == 0) {
        target = std::strtoull(op.c_str() + skip, nullptr, 16);
        return true;
    }
    const auto at = op.find("[rip ");
    if (at == std::string::npos) return false;
    const auto displacement = std::strtoull(op.c_str() + at + 7, nullptr, 0);
    const auto next = in.address + (in.bytes.size() + 1) / 3;
    target = op[at + 5] == '-' ? next - displacement : next + displacement;
    return true;
}
}

std::vector<Match> find_strings(std::span<const std::uint8_t> bytes, std::size_t minimum, std::size_t limit) {
    std::vector<Match> result;
    std::string current;
    for (std::size_t i = 0; i <= bytes.size() && result.size() < limit; ++i) {
        if (i < bytes.size() && bytes[i] >= 32 && bytes[i] < 127) {
            current += static_cast<char>(bytes[i]);
            continue;
        }
        if (current.size() >= minimum) result.push_back({i - current.size(), current.substr(0, 200)});
        current.clear();
    }
    return result;
}

std::vector<Match> find_pattern(std::span<const std::uint8_t> bytes, const std::string& pattern, std::size_t limit) {
    std::vector<int> wanted;
    std::istringstream input(pattern);
    for (std::string token; input >> token;) {
        if (token == "??") { wanted.push_back(-1); continue; }
        if (token.size() != 2 || token.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos)
            throw std::runtime_error("Motif invalide (exemple : 48 8B ?? C3)");
        wanted.push_back(std::stoi(token, nullptr, 16));
    }
    if (wanted.empty()) throw std::runtime_error("Motif vide");
    std::vector<Match> result;
    for (std::size_t i = 0; i + wanted.size() <= bytes.size() && result.size() < limit; ++i) {
        std::size_t j = 0;
        while (j < wanted.size() && (wanted[j] < 0 || bytes[i + j] == wanted[j])) ++j;
        if (j == wanted.size()) result.push_back({i, pattern});
    }
    return result;
}

std::vector<Match> find_functions(std::span<const std::uint8_t> bytes, const ParsedBinary& binary, Architecture arch) {
    std::set<std::uint64_t> targets;
    if (binary.entry_point_mapped) targets.insert(binary.entry_point);
    forEachInstruction(bytes, binary, arch, [&](const Instruction& in) {
        std::uint64_t target = 0;
        if ((in.mnemonic != "call" && in.mnemonic != "bl") || !targetOf(in, target)) return;
        for (const auto& s : binary.sections)
            if (target >= s.virtual_address && target - s.virtual_address < s.file_size) targets.insert(target);
    });
    std::vector<Match> result;
    for (const auto t : targets) result.push_back({t, "fonction"});
    return result;
}

std::vector<Match> find_references(std::span<const std::uint8_t> bytes, const ParsedBinary& binary,
                                   Architecture arch, std::uint64_t wanted) {
    std::vector<Match> result;
    forEachInstruction(bytes, binary, arch, [&](const Instruction& in) {
        std::uint64_t target = 0;
        if (targetOf(in, target) && target == wanted)
            result.push_back({in.address, in.mnemonic + " " + in.operands});
    });
    return result;
}
} // namespace debugger
