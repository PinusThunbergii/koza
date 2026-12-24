#include "equalizer.h"

enum { RATE_48K = 48000 };

void eq_key(struct equalizer *eq, bool down, uint32_t ms) {
    (void)button_sample(&eq->key, down, ms);
    switch (gesture_sample(&eq->gesture, eq->key.stable, ms)) {
    case GESTURE_TAP:
        eq->preset = (enum preset)((eq->preset + 1u) % EQ_COUNT);
        break;
    case GESTURE_DOUBLE:
        eq->preset = (enum preset)((eq->preset + EQ_COUNT - 1u) % EQ_COUNT);
        break;
    case GESTURE_HOLD:
        eq->preset = EQ_FLAT;
        break;
    default:
        return;
    }
    ++eq->events;
}

void eq_rate(struct equalizer *eq, uint32_t hz) {
    if (hz < 8000u || hz > 384000u)
        hz = RATE_48K;
    // 1/32 at 48 kHz: a split around 243 Hz; 20 ms is hz / 50 frames.
    eq->alpha = (float)RATE_48K / 32.0f / (float)hz;
    eq->slew = 50.0f / (float)hz;
}

void eq_start(struct equalizer *eq) {
    eq->low[0] = eq->low[1] = 0.0f;
    eq->warm = eq->preset == EQ_WARM ? 1.0f : 0.0f;
    eq->clear = eq->preset == EQ_CLEAR ? 1.0f : 0.0f;
}

// The weight at the end of a block of count frames.
static float slewed(float weight, float step, unsigned count, bool selected) {
    const float move = step * (float)count;
    if (selected)
        return weight + move < 1.0f ? weight + move : 1.0f;
    return weight > move ? weight - move : 0.0f;
}

// Clamp to 24 bits; the value is within twice full scale, so it converts.
static inline int32_t pcm24(float out) {
    int32_t v = (int32_t)out;
#if defined(__ARM_ARCH) && __ARM_ARCH >= 7
    __asm("ssat %0, #24, %1" : "=r"(v) : "r"(v));
#else
    v = v > PCM24_MAX ? PCM24_MAX : v < PCM24_MIN ? PCM24_MIN : v;
#endif
    return v;
}

// Warm = (x + low) / 2 and clear = (2x - low) / 3, both peak bounded, mixed
// with x by their weights w and c: out = x + w (low - x) / 2 - c (x + low) / 3,
// that is a x + b low with a = 1 - w / 2 - c / 3 and b = w / 2 - c / 3. The
// weights move linearly across a block; flat with both at zero passes the
// block untouched.
void eq_render(struct equalizer *eq, struct frame24 *block, unsigned count) {
    if (eq->alpha == 0.0f)
        eq_rate(eq, RATE_48K);
    if (!count)
        return;
    const float warm = slewed(eq->warm, eq->slew, count, eq->preset == EQ_WARM);
    const float clear = slewed(eq->clear, eq->slew, count, eq->preset == EQ_CLEAR);
    if (warm == 0.0f && clear == 0.0f && eq->warm == 0.0f && eq->clear == 0.0f) {
        // The history restarts from the signal when a mix comes back.
        eq->low[0] = (float)block[count - 1].left;
        eq->low[1] = (float)block[count - 1].right;
        return;
    }
    const float third = 1.0f / 3.0f, per = 1.0f / (float)count;
    float b = 0.5f * eq->warm - third * eq->clear;
    float a = 1.0f - 0.5f * eq->warm - third * eq->clear;
    const float b_end = 0.5f * warm - third * clear, a_end = 1.0f - 0.5f * warm - third * clear;
    const float da = (a_end - a) * per, db = (b_end - b) * per;
    float l = eq->low[0], r = eq->low[1];
    const float alpha = eq->alpha;
    for (unsigned i = 0; i < count; ++i) {
        a += da;
        b += db;
        const float x = (float)block[i].left, y = (float)block[i].right;
        l += alpha * (x - l);
        r += alpha * (y - r);
        block[i].left = pcm24(a * x + b * l);
        block[i].right = pcm24(a * y + b * r);
    }
    eq->low[0] = l;
    eq->low[1] = r;
    eq->warm = warm;
    eq->clear = clear;
}
