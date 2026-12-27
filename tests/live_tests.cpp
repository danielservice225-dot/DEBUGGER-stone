#include "debugger/live_session.hpp"
#include <cstdio>
#include <cstdlib>
#include <string>

#ifdef _MSC_VER
#define NOINLINE __declspec(noinline)
#else
#define NOINLINE __attribute__((noinline))
#endif
extern "C" NOINLINE int stone_target(int x) { volatile int v = x; return v * 3; }

#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); std::exit(1); } } while (0)

int main(int argc, char** argv) {
    if (argc > 1) { volatile int v = 0; v = stone_target(2); v = stone_target(v); return v == 18 ? 7 : 1; }
    using debugger::State;
    debugger::LiveSession s;
    s.launch(argv[0], {"child"});
    CHECK(s.state() == State::stopped);
    const auto address = reinterpret_cast<std::uint64_t>(&stone_target);
    const auto before = s.read(address, 4);
    s.toggleBreakpoint(address);
    CHECK(s.read(address, 4) == before);
    s.resume(); s.wait();
    CHECK(s.pc() == address);
    const auto ret = s.read(s.sp(), 8);
    CHECK(ret.size() == 8);
    static volatile unsigned char cell[2] = {1, 2};
    const auto data = reinterpret_cast<std::uint64_t>(&cell[0]);
    s.write(data, {9, 8});
    CHECK((s.read(data, 2) == std::vector<std::uint8_t>{9, 8}));
    s.write(address, before);
    CHECK(s.hasBreakpoint(address));
    s.stepInto();
    CHECK(s.pc() != address);
    s.resume(); s.wait();
    CHECK(s.pc() == address);
    s.toggleBreakpoint(address);
    s.resume(); s.wait();
    CHECK(s.state() == State::exited);
    CHECK(s.reason() == "Terminé, code 7");

    s.launch(argv[0], {"child"});
    for (int i = 0; i < 200 && s.state() == State::stopped; ++i) { s.stepOver(); s.wait(); }
    CHECK(s.state() != State::running);
    std::puts("live tests passed");
}
