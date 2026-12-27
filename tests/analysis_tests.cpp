#include "debugger/analysis.hpp"
#include <cstdio>
#include <cstdlib>
#include <exception>

#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); std::exit(1); } } while (0)

int main() {
    using namespace debugger;
    const std::vector<std::uint8_t> data{0xe8, 1, 0, 0, 0, 0xc3, 0xc3, 0, 'h', 'e', 'l', 'l', 'o', 0};
    ParsedBinary binary;
    binary.sections.push_back({".text", 0, 7, 0x1000, true});
    const auto strings = find_strings(data);
    CHECK(strings.size() == 1 && strings[0].where == 8 && strings[0].text == "hello");
    const auto hits = find_pattern(data, "E8 ?? 00");
    CHECK(hits.size() == 1 && hits[0].where == 0);
    bool refused = false;
    try { find_pattern(data, "zz"); } catch (const std::exception&) { refused = true; }
    CHECK(refused);
    const auto functions = find_functions(data, binary, Architecture::x86_64);
    CHECK(functions.size() == 1 && functions[0].where == 0x1006);
    const auto refs = find_references(data, binary, Architecture::x86_64, 0x1006);
    CHECK(refs.size() == 1 && refs[0].where == 0x1000);
    std::puts("analysis tests passed");
}
