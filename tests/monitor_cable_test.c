#include "monitor.h"
#include "monitor_live.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

// Same synthetic 180 Hz burst after a pause in both cable profiles.
// 12 counts peak gives about 8.5 RMS at the input. Measure the first
// 20 ms separately so a slow onset is visible even if levels later match.
static void check_burst(void) {
    struct monitor state = {0};
    struct monitor_live live = {0};
    struct stereo slots[MONITOR_SLOTS][PCM_BLOCK] = {0};
    int16_t mic[PCM_BLOCK] = {0};
    uint64_t energy[2] = {0};
    for (unsigned ms = 0; ms < 300; ms++) {
        if (ms >= 100)
            for (unsigned i = 0; i < PCM_BLOCK; i++) {
                double t = ((ms - 100) * PCM_BLOCK + i) / 48000.0;
                mic[i] = (int16_t)lround(12 * sin(6.283185307179586 * 180 * t));
            }
        struct stereo *out = slots[(ms + MONITOR_DELAY_BLOCKS) % MONITOR_SLOTS];
        memset(out, 0, sizeof slots[0]);
        assert(monitor_render(&state, ms, ms + 1, mic, slots, true));
        assert(monitor_live_process(&live, out));
        for (unsigned i = 0; i < PCM_BLOCK; i++) {
            int x = out[i].left;
            assert(x == out[i].right && x >= -LIVE_PEAK && x <= LIVE_PEAK);
            if (ms < 100)
                assert(!x);
            else
                energy[ms >= 120] += (unsigned)(x * x);
        }
    }
    double onset = sqrt((double)energy[0] / (20 * PCM_BLOCK));
    double rest = sqrt((double)energy[1] / (180 * PCM_BLOCK));
    printf("180 Hz burst, onset RMS %.2f, rest RMS %.2f\n", onset, rest);
#ifdef KOZA_MONITOR_FAST
    assert(onset > 780 && onset < 810 && rest > 860 && rest < 900);
#else
    assert(onset > 90 && onset < 100 && rest > 90 && rest < 100);
#endif
}

#ifdef KOZA_MONITOR_FAST

static void fill(struct stereo b[PCM_BLOCK], int16_t x) {
    for (unsigned i = 0; i < PCM_BLOCK; i++)
        b[i] = (struct stereo){x, x};
}

static void check_onset(void) {
    struct monitor_live s = {0};
    struct stereo b[PCM_BLOCK];
    for (unsigned ms = 0; ms < 100; ms++) {
        fill(b, 2);
        assert(monitor_live_process(&s, b));
        assert(s.level.gain_q8 == 256);
    }
    // RMS 6 never activates gain in the original profile.
    assert(monitor_gain_q8(36 * PCM_BLOCK, 6, PCM_BLOCK) == 256);
    for (unsigned ms = 1; ms <= 4; ms++) {
        fill(b, 6);
        assert(monitor_live_process(&s, b));
        assert(s.level.gain_q8 == (1 + 2 * ms) * 256);
        for (unsigned i = 1; i < PCM_BLOCK; i++)
            assert(b[i].left >= b[i - 1].left);
    }
    assert(b[PCM_BLOCK - 1].left == 972);
    for (unsigned ms = 0; ms < 10; ms++) {
        fill(b, 0);
        b[9] = (struct stereo){20, 20};
        assert(monitor_live_process(&s, b));
        assert(s.level.gain_q8 == 9 * 256 && b[9].left == 3240);
    }
    fill(b, 2);
    assert(monitor_live_process(&s, b) && s.level.gain_q8 == 256);
    for (unsigned ms = 0; ms < 4; ms++) {
        fill(b, 3);
        assert(monitor_live_process(&s, b));
    }
    assert(s.level.gain_q8 == 9 * 256);
    // A loud first sample must be limited even at maximum gain.
    fill(b, 0);
    b[0] = (struct stereo){-768, -768};
    assert(monitor_live_process(&s, b));
    assert(b[0].left == -LIVE_PEAK && s.level.gain_q8 == 128);
    fill(b, 128);
    assert(monitor_live_process(&s, b));
    fill(b, 128);
    assert(monitor_live_process(&s, b));
    assert(b[0].left == LIVE_RMS);
    fill(b, 1024);
    assert(!monitor_live_process(&s, b) && s.stop == LIVE_INPUT);
    fill(b, 6);
    assert(!monitor_live_process(&s, b) && s.stop == LIVE_INPUT);
    for (unsigned i = 0; i < PCM_BLOCK; i++)
        assert(!b[i].left && !b[i].right);
}

static void check_latency(void) {
    struct monitor state = {0};
    struct monitor_live live = {0};
    struct stereo slots[MONITOR_SLOTS][PCM_BLOCK] = {0};
    int16_t mic[PCM_BLOCK] = {0};
    // Block 40 sample 7 must arrive at block 42 sample 7, across counter wrap.
    for (unsigned i = 0; i <= 42; i++) {
        uint32_t rx = UINT32_MAX - 40 + i;
        struct stereo *playing = slots[rx % MONITOR_SLOTS];
        for (unsigned j = 0; j < PCM_BLOCK; j++) {
            if (i == 42 && j == 7) {
                assert(playing[j].left > 0 && playing[j].left == playing[j].right);
                break;
            }
            assert(!playing[j].left && !playing[j].right);
        }
        memset(playing, 0, sizeof slots[0]);
        mic[7] = i == 40 ? 512 : 0;
        assert(monitor_render(&state, rx, rx + 1, mic, slots, true));
        assert(monitor_live_process(&live, slots[(rx + 2) % MONITOR_SLOTS]));
    }
    struct stereo saved[MONITOR_SLOTS][PCM_BLOCK];
    memcpy(saved, slots, sizeof saved);
    uint32_t next = state.next;
    assert(!monitor_render(&state, next, next + 2, mic, slots, true));
    assert(state.fault && !monitor_render(&state, next, next + 1, mic, slots, true));
    state = (struct monitor){0};
    assert(!monitor_render(&state, next, next, mic, slots, true));
    assert(!memcmp(saved, slots, sizeof slots));
}

#endif

int main(void) {
    check_burst();
#ifdef KOZA_MONITOR_FAST
    check_onset();
    check_latency();
#endif
}
