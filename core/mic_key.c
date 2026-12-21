#include "mic_key.h"

bool mic_key_sample(struct mic_key *k, int16_t x) {
    const int32_t rise = (int32_t)x - k->prev[0];
    k->prev[0] = k->prev[1];
    k->prev[1] = x;
    if (k->down) {
        if (x <= MIC_KEY_RELEASE || ++k->count >= MIC_KEY_STUCK) {
            k->down = false;
            k->count = MIC_KEY_DEAD;
        }
        return k->down;
    }
    if (k->confirm) {
        if (x < MIC_KEY_HOLD) {
            k->confirm = 0; // not the key's decay
        } else if (!--k->confirm) {
            k->down = true;
            k->count = 0;
        }
        return k->down;
    }
    if (k->count) {
        --k->count;
        return false;
    }
    if (rise >= MIC_KEY_JUMP && x >= MIC_KEY_PEAK)
        k->confirm = MIC_KEY_CONFIRM;
    return false;
}
