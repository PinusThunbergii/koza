#include "echo48.h"
#include "monitor.h"
#include "monitor_level.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static void alternating(struct stereo b[PCM_BLOCK], int x) {
    for (unsigned i = 0; i < PCM_BLOCK; i++) {
        int16_t v = (int16_t)(i % 2 ? -x : x);
        b[i] = (struct stereo){v, v};
    }
}
static unsigned energy_of(const struct stereo b[PCM_BLOCK]) {
    unsigned energy = 0;
    for (unsigned i = 0; i < PCM_BLOCK; i++) {
        int y = b[i].left;
        assert(b[i].right == y && y >= -LEVEL_PEAK && y <= LEVEL_PEAK);
        energy += (unsigned)(y * y);
    }
    assert(energy <= 4608u * 4608 * PCM_BLOCK);
    return energy;
}
static void check_bounds(void) {
    struct stereo b[PCM_BLOCK];
    struct monitor_level s = {0};
    for (unsigned k = 0; k < 96; k++) {
        alternating(b, 16);
        assert(monitor_level_predict(&s, b));
        assert(s.gain_q8 == (k + 1) * 16);
        energy_of(b);
    }
    assert(b[0].left == 3408 && b[47].left == -3456);
    for (unsigned ms = 0; ms < 10; ms++) {
        alternating(b, 0);
        b[1] = (struct stereo){55, 55};
        assert(monitor_level_predict(&s, b));
        assert(s.gain_q8 == 1536);
        energy_of(b);
    }
    alternating(b, 0);
    assert(monitor_level_predict(&s, b) && s.gain_q8 == 256 && !energy_of(b));
    alternating(b, 0);
    b[47] = (struct stereo){-768, -768};
    assert(monitor_level_predict(&s, b));
    assert(s.gain_q8 == 128 && b[47].left == -13824);
    energy_of(b);
    alternating(b, 1023);
    assert(monitor_level_predict(&s, b));
    assert(s.gain_q8 == 32);
    energy_of(b);
    for (unsigned k = 0; k < 150; k++) {
        alternating(b, 7);
        assert(monitor_level_predict(&s, b));
        assert(s.gain_q8 <= 256);
    }
    for (unsigned k = 0; k < 2; k++) {
        s = (struct monitor_level){0};
        alternating(b, 50);
        b[47] = k ? (struct stereo){1024, 1024} : (struct stereo){-2, 2};
        assert(!monitor_level_predict(&s, b) && s.fault && !energy_of(b));
        alternating(b, 50);
        assert(!monitor_level_predict(&s, b) && !energy_of(b));
    }
}
static struct echo48 clip;
static void compare_echo(void) {
    // Identical steady waveform in every 1 ms block. Compare against the
    // actual middle copy after both ramps have settled.
    struct monitor_level s = {0};
    struct stereo b[PCM_BLOCK], live[PCM_BLOCK];
    for (unsigned ms = 0; ms < 3000; ms++) {
        alternating(b, 33);
        memcpy(live, b, sizeof live);
        assert(monitor_level_predict(&s, live));
        assert(echo48_process(&clip, ms, b, ECHO48_COMPARE));
        if (ms >= 2010 && ms < 2240) {
            for (unsigned i = 0; i < PCM_BLOCK; i++)
                assert(live[i].left == 24 * b[i].left);
        }
    }
}
static void check_low_tones(void) {
    const unsigned frequencies[] = {80, 100, 150, 220, 440, 1000};
    for (unsigned f = 0; f < sizeof frequencies / sizeof frequencies[0]; f++) {
        struct monitor_level s = {0};
        struct stereo b[PCM_BLOCK];
        uint64_t energy = 0;
        for (unsigned ms = 0; ms < 300; ms++) {
            for (unsigned i = 0; i < PCM_BLOCK; i++) {
                double phase = 6.283185307179586 * frequencies[f] * (ms * PCM_BLOCK + i) / 48000;
                int16_t v = (int16_t)lround(25 * sin(phase));
                b[i] = (struct stereo){v, v};
            }
            assert(monitor_level_predict(&s, b));
            unsigned e = energy_of(b);
            if (ms >= 150)
                energy += e;
        }
        // At low frequencies a block near a crest can be nearly constant.
        // The 4608 block RMS ceiling then limits a sine to about 4608/sqrt(2)
        // RMS over a complete period. Faster tones approach 25*216/sqrt(2).
        double rms = sqrt((double)energy / (150 * PCM_BLOCK));
        printf("%u Hz predicted RMS %.1f\n", frequencies[f], rms);
        assert(rms >= 0.98 * 4608 / sqrt(2.0) && rms <= 1.02 * 25 * 216 / sqrt(2.0));
    }
}
static void check_schedule(void) {
    struct monitor state = {0};
    struct monitor_level s = {0};
    struct stereo slots[MONITOR_SLOTS][PCM_BLOCK] = {0};
    int16_t mic[PCM_BLOCK] = {0};
    for (unsigned i = 0; i < 200; i++) {
        struct stereo *playing = slots[i % MONITOR_SLOTS];
        if (i < 153)
            assert(!energy_of(playing));
        if (i == 153)
            assert(playing[6].left == 0 && playing[7].left > 0);
        memset(playing, 0, sizeof slots[0]);
        unsigned target = (i + MONITOR_DELAY_BLOCKS) % MONITOR_SLOTS;
        memset(slots[target], 0, sizeof slots[target]);
        mic[7] = i == 150 ? 4096 : 0;
        assert(monitor_render(&state, i, i + 1, mic, slots, true));
        assert(monitor_level_predict(&s, slots[target]));
        energy_of(slots[target]);
    }
}
int main(void) {
    check_bounds();
    compare_echo();
    check_schedule();
    check_low_tones();
}
