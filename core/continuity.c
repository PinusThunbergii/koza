#include "continuity.h"

void continuity_sample(struct continuity *state, int16_t left, int16_t right) {
    if (!left && !right) {
        if (state->frames)
            ++state->padding;
        return;
    }
    // The odd right channel reserves stereo zero for boundary padding.
    uint32_t low = (uint32_t)(left + 8192);
    uint32_t code = (uint32_t)(right + 8191);
    uint32_t seen = UINT32_MAX;
    if (low < 16384u && code < 16384u && !(code & 1u))
        seen = low | (((code >> 1) ^ (low & 8191u)) << 14);
    if (seen != state->next || state->padding) {
        if (!state->errors) {
            state->first_expected = state->next;
            state->first_seen = seen;
        }
        ++state->errors;
        state->silence += state->padding;
        state->padding = 0;
    }
    ++state->frames;
    state->next = (seen == UINT32_MAX ? state->next : seen) + 1u;
}
