#include "output.h"

void output_abort(struct output *state) {
    *state = (struct output){.fault = true};
}

bool output_target(struct output *state, unsigned gain_q15) {
    if (state->fault || gain_q15 > OUTPUT_UNITY) {
        output_abort(state);
        return false;
    }
    if (state->target_q15 != gain_q15) {
        state->initial_q15 = state->gain_q15;
        state->target_q15 = (uint16_t)gain_q15;
        state->progress = 0;
    }
    return true;
}

static int16_t scale(int16_t sample, uint16_t gain) {
    return (int16_t)(((int32_t)sample * gain) / OUTPUT_UNITY);
}

bool output_render(struct output *state, struct stereo block[PCM_BLOCK], size_t valid_frames) {
    if (!block || valid_frames != PCM_BLOCK)
        output_abort(state);
    if (!block)
        return false;
    if (state->fault || (state->target_q15 == 0 && state->gain_q15 == 0)) {
        for (unsigned i = 0; i < PCM_BLOCK; ++i)
            block[i] = (struct stereo){0};
        return !state->fault;
    }
    for (unsigned i = 0; i < PCM_BLOCK; ++i) {
        if (state->progress < OUTPUT_RAMP_FRAMES) {
            ++state->progress;
            int32_t delta = (int32_t)state->target_q15 - state->initial_q15;
            state->gain_q15 =
                (uint16_t)(state->initial_q15 + delta * state->progress / OUTPUT_RAMP_FRAMES);
        }
        block[i].left = scale(block[i].left, state->gain_q15);
        block[i].right = scale(block[i].right, state->gain_q15);
    }
    return true;
}
