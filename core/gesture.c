#include "gesture.h"

enum gesture gesture_sample(struct gesture_state *s, bool down, uint32_t ms) {
    enum gesture event = GESTURE_NONE;
    if (!s->down && s->pending && ms - s->since_ms >= 300u) {
        s->pending = false;
        event = GESTURE_TAP;
    }
    if (s->down && !s->held && ms - s->since_ms >= 650u) {
        s->held = true;
        s->pending = false;
        event = GESTURE_HOLD;
    }
    if (s->down != down) {
        s->down = down;
        s->since_ms = ms;
        if (down) {
            s->held = false;
        } else if (!s->held) {
            if (s->pending)
                event = GESTURE_DOUBLE;
            s->pending = !s->pending;
        }
    }
    return event;
}
