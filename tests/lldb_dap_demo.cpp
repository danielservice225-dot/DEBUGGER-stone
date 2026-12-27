#include <cstdint>
volatile std::int32_t watched_value = 42;

int main() {
    watched_value = 43;
    watched_value += 1;
    return watched_value;
}
