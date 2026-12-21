#include "gesture.h"

enum { TAP_GAP_MS = 300, HOLD_MS = 650, LONG_MS = 2000 };

enum gesture gesture_sample(struct gesture_state *s, bool down, uint32_t ms) {
    enum gesture event = GESTURE_NONE;
    if (!s->down && s->pending && ms - s->since_ms >= TAP_GAP_MS) {
        s->pending = false;
        event = GESTURE_TAP;
    }
    if (s->down && !s->held && ms - s->since_ms >= HOLD_MS) {
        s->held = true;
        s->pending = false;
        if (!s->long_hold)
            event = GESTURE_HOLD;
    }
    if (s->long_hold && s->down && s->held && !s->long_held && ms - s->since_ms >= LONG_MS) {
        s->long_held = true;
        event = GESTURE_LONG;
    }
    if (s->down != down) {
        const bool was_held = s->held, was_long = s->long_held;
        s->down = down;
        s->since_ms = ms;
        if (down) {
            s->held = false;
            s->long_held = false;
        } else if (was_held) {
            if (s->long_hold && !was_long)
                event = GESTURE_HOLD;
        } else {
            if (s->pending)
                event = GESTURE_DOUBLE;
            s->pending = !s->pending;
        }
    }
    return event;
}
