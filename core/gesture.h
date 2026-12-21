#ifndef KOZA_GESTURE_H
#define KOZA_GESTURE_H
#include <stdbool.h>
#include <stdint.h>

enum gesture { GESTURE_NONE, GESTURE_TAP, GESTURE_DOUBLE, GESTURE_HOLD, GESTURE_LONG };
struct gesture_state {
    uint32_t since_ms;
    bool long_hold; // set by the caller: holds at release, long holds at 2 s
    bool down, pending, held, long_held;
};

// Supply a debounced level. A held second press supersedes the first tap.
// A hold is reported at 0.65 s while down; with long_hold set, a hold of
// 0.65-2 s is reported at release instead, and a long hold at 2 s while down.
enum gesture gesture_sample(struct gesture_state *s, bool down, uint32_t ms);
#endif
