#include "cadence.h"

bool cadence_observe(struct cadence *state, uint32_t measured_frames) {
    if (measured_frames < CADENCE_NOMINAL - 2u || measured_frames > CADENCE_NOMINAL + 2u)
        return false;
    state->window_frames = measured_frames;
    return true;
}

uint32_t cadence_next(struct cadence *state) {
    uint32_t frames = state->window_frames ? state->window_frames : CADENCE_NOMINAL;
    state->phase += frames;
    uint32_t packet = state->phase / CADENCE_SLOTS;
    state->phase %= CADENCE_SLOTS;
    return packet;
}
