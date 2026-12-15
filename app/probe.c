#include <stdint.h>

uint32_t koza_probe(uint32_t seed);

// Callable smoke test. Only the caller's stack is used. No board I/O or runtime.
uint32_t koza_probe(uint32_t seed) {
    volatile uint32_t words[8];
    for (uint32_t i = 0; i < 8u; ++i) {
        words[i] = seed ^ (1u << i);
    }
    for (uint32_t i = 0; i < 8u; ++i) {
        if (words[i] != (seed ^ (1u << i))) {
            return 0;
        }
    }
    return seed ^ 0x4B4F5A41u;
}
