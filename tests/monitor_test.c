#include "monitor.h"
#include <assert.h>
#include <string.h>

int main(void) {
    struct monitor state = {0};
    struct stereo slots[MONITOR_SLOTS][PCM_BLOCK] = {0};
    int16_t mic[PCM_BLOCK] = {0};
    for (unsigned i = 0; i < PCM_BLOCK; i++)
        mic[i] = i % 2 ? -4000 : 4000;
    // Two minutes, including wrap of the common block number.
    for (unsigned i = 0; i < 120000; i++) {
        uint32_t rx = UINT32_MAX - 10u + i;
        uint32_t tx = rx + 1 + (i % 2);
        struct stereo active[PCM_BLOCK];
        memcpy(active, slots[tx % 4], sizeof active);
        struct stereo *out = slots[(rx + 3) % 4];
        for (unsigned j = 0; j < PCM_BLOCK; j++)
            out[j] = (struct stereo){100, -100};
        assert(monitor_render(&state, rx, tx, mic, slots, true));
        assert(!memcmp(active, slots[tx % 4], sizeof active));
        assert(out[1].left < 100 && out[1].left - out[1].right == 200);
    }
    struct stereo saved[MONITOR_SLOTS][PCM_BLOCK];
    memcpy(saved, slots, sizeof saved);
    uint32_t next = state.next;
    assert(!monitor_render(&state, next - 1, next, mic, slots, true));
    assert(state.fault && !state.tracking && !state.mixer.gain_q15);
    assert(!monitor_render(&state, next, next + 1, mic, slots, true));
    for (unsigned offset = 0; offset <= 4; offset++) {
        if (offset == 1 || offset == 2)
            continue;
        state = (struct monitor){0};
        assert(!monitor_render(&state, next, next + offset, mic, slots, true));
        assert(state.fault);
    }
    state = (struct monitor){0};
    assert(!monitor_render(&state, next, next + 1, NULL, slots, true));
    assert(state.fault);
    assert(!memcmp(saved, slots, sizeof saved));
    state = (struct monitor){0};
    assert(monitor_render(&state, next, next + 1, mic, slots, false));
    assert(!monitor_render(&state, next + 2, next + 3, mic, slots, true));
    assert(!memcmp(saved, slots, sizeof saved));

    // A single impulse enters at block 5, sample 7. Observe the TX timeline
    // independently of the producer, including wrap of the four-slot ring.
    memset(slots, 0, sizeof slots);
    memset(mic, 0, sizeof mic);
    state = (struct monitor){0};
    for (uint32_t active = 1; active <= 8; active++) {
        struct stereo *playing = slots[active % 4];
        for (unsigned j = 0; j < PCM_BLOCK; j++) {
            int16_t expected = active == 8 && j == 7 ? 1024 : 0;
            if (active < 8 || j <= 7) {
                assert(playing[j].left == expected && playing[j].right == expected);
            }
        }
        memset(playing, 0, sizeof slots[0]);
        mic[7] = active == 6 ? 16384 : 0;
        assert(monitor_render(&state, active - 1, active, mic, slots, true));
    }
}
