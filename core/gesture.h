#ifndef KOZA_GESTURE_H
#define KOZA_GESTURE_H
#include <stdbool.h>
#include <stdint.h>

enum gesture { GESTURE_NONE, GESTURE_TAP, GESTURE_DOUBLE, GESTURE_HOLD };
struct gesture_state {
    uint32_t since_ms;
    bool down, pending, held;
};

// Supply a debounced level. A held second press supersedes the first tap.
enum gesture gesture_sample(struct gesture_state *s, bool down, uint32_t ms);
#endif
