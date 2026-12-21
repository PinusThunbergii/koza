#include "mic_key.h"

static bool loud(int32_t x, int32_t limit) {
    return x >= limit || x <= -limit;
}

static void pending(struct mic_key *k, int16_t x) {
    const uint16_t age = ++k->pending;
    if ((age <= MIC_KEY_CONFIRM && x < MIC_KEY_HOLD) ||
        (age >= MIC_KEY_SETTLE_FROM && loud(x, MIC_KEY_SETTLED))) {
        k->pending = 0; // not the key's decay: music, a knock
    } else if (age >= MIC_KEY_SETTLE) {
        k->pending = 0;
        k->down = true;
        k->count = 0;
    }
}

bool mic_key_sample(struct mic_key *k, int16_t x) {
    const int32_t rise = (int32_t)x - k->prev[0];
    // Whether the microphone was quiet up to two samples ago, before the jump.
    const bool was_quiet = k->quiet >= MIC_KEY_BEFORE;
    k->quiet = loud(k->prev[0], MIC_KEY_LOUD) ? 0
               : k->quiet < MIC_KEY_BEFORE    ? (uint16_t)(k->quiet + 1)
                                              : k->quiet;
    k->prev[0] = k->prev[1];
    k->prev[1] = x;
    if (k->down) {
        if (x <= MIC_KEY_RELEASE || ++k->count >= MIC_KEY_STUCK) {
            k->down = false;
            k->count = MIC_KEY_DEAD;
        }
        return k->down;
    }
    if (k->pending) {
        pending(k, x);
        return k->down;
    }
    if (k->count) {
        --k->count;
        return false;
    }
    if (rise >= MIC_KEY_JUMP && x >= MIC_KEY_PEAK && was_quiet)
        k->pending = 1;
    return false;
}
