#include "transparency.h"
#include <assert.h>

int main(void) {
    struct transparency state = {0};
    int16_t mic[PCM_BLOCK] = {0};
    struct stereo out[PCM_BLOCK] = {0};
    for (unsigned i = 0; i < PCM_BLOCK; i++)
        mic[i] = INT16_MIN;
    for (unsigned block = 0; block < 3; block++)
        transparency_mix(&state, out, mic, true);
    assert(state.gain_q15 == MONITOR_GAIN);
    for (unsigned i = 0; i < PCM_BLOCK; i++) {
        assert(!out[i].left && !out[i].right);
        mic[i] = INT16_MAX;
    }
    out[1] = (struct stereo){INT16_MAX - 2, -40};
    transparency_mix(&state, out, mic, true);
    assert(out[0].left == MONITOR_PEAK && out[0].right == MONITOR_PEAK);
    assert(out[1].left == INT16_MAX && out[1].right == -38);
    for (unsigned block = 0; block < 80; block++)
        transparency_mix(&state, out, mic, true);
    out[0] = (struct stereo){0};
    transparency_mix(&state, out, mic, true);
    assert(!out[0].left);
    for (unsigned i = 0; i < PCM_BLOCK; i++)
        mic[i] = INT16_MIN;
    out[0] = (struct stereo){0};
    out[1] = (struct stereo){40, INT16_MIN + 2};
    transparency_mix(&state, out, mic, true);
    assert(out[0].left == -MONITOR_PEAK);
    assert(out[1].left == 38 && out[1].right == INT16_MIN);
    for (unsigned block = 0; block < 3; block++)
        transparency_mix(&state, out, mic, false);
    assert(!state.gain_q15);
    mic[1] = INT16_MAX;
    out[1] = (struct stereo){55, -55};
    transparency_mix(&state, out, mic, false);
    assert(out[1].left == 55 && out[1].right == -55);
    transparency_mix(&state, out, mic, true);
    struct stereo old = out[1];
    transparency_mix(&state, out, NULL, true);
    assert(!state.initialized && !state.gain_q15 && !state.mean_q8);
    assert(out[1].left == old.left && out[1].right == old.right);
}
