#include "equalizer.h"

// 20 ms at 48 kHz. The two weights always sum to at most RAMP.
enum { RAMP = 960, FRACTION = 256 };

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

void eq_start(struct equalizer *eq) {
    eq->low[0] = eq->low[1] = 0;
    eq->warm = eq->preset == EQ_WARM ? RAMP : 0;
    eq->clear = eq->preset == EQ_CLEAR ? RAMP : 0;
}

static int32_t slew(int32_t weight, bool selected) {
    if (selected)
        return weight < RAMP ? weight + 1 : RAMP;
    return weight > 0 ? weight - 1 : 0;
}

static int16_t channel(struct equalizer *eq, unsigned index, int32_t sample) {
    // One-pole split around 243 Hz, Q8 history. Keep it warm even in bypass.
    int32_t *history = &eq->low[index];
    *history += (sample * FRACTION - *history) / 32;
    int32_t low = *history / FRACTION;
    // Warm = (x + low)/2, clear = (2x - low)/3. Both are peak bounded.
    // Interpolate in one division. Worst numerator is below 190 million.
    int32_t mix = 6 * (RAMP - eq->warm - eq->clear) * sample + 3 * eq->warm * (sample + low) +
                  2 * eq->clear * (2 * sample - low);
    return (int16_t)(mix / (6 * RAMP));
}

void eq_render(struct equalizer *eq, struct stereo *block, unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
        eq->warm = slew(eq->warm, eq->preset == EQ_WARM);
        eq->clear = slew(eq->clear, eq->preset == EQ_CLEAR);
        block[i].left = channel(eq, 0, block[i].left);
        block[i].right = channel(eq, 1, block[i].right);
    }
}
