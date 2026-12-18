#include "monitor.h"
#include "monitor_live.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

// A 100 ms linear sweep after 50 ms of silence. Noise is a percentage
// of the peak amplitude. Run separate binaries so an early stop in one
// profile cannot truncate the other measurements.
struct counts {
    unsigned total, stopped, worst;
};

static void probe(struct counts *c, unsigned hz, int sweep, unsigned noise, unsigned phase) {
    struct monitor state = {0};
    struct monitor_live live = {0};
    struct stereo slots[MONITOR_SLOTS][MONITOR_FRAMES] = {0};
    uint32_t seed = 73 + 113 * phase + hz;
    unsigned stop = 0;
    for (unsigned n = 0; n < 300; n++) {
        monitor_sample mic[MONITOR_FRAMES] = {0};
        for (unsigned j = 0; n >= 100 && j < MONITOR_FRAMES; j++) {
            double t = ((n - 100) * MONITOR_FRAMES + j) / 48000.0;
            double angle = 6.283185307179586 * (hz + sweep * 5.0 * t) * t + 0.73 * phase;
            seed = 1664525u * seed + 1013904223u;
            double random = (seed >> 8) / 8388608.0 - 1;
            mic[j] = (int32_t)lround(220 * (sin(angle) + noise * 0.01 * random));
        }
        assert(monitor_render(&state, n, n + 1, mic, slots, true));
        struct stereo *b = slots[(n + MONITOR_DELAY_BLOCKS) % MONITOR_SLOTS];
        if (!monitor_live_process(&live, b)) {
            assert(live.stop == LIVE_TONE && n >= 100);
            stop = n + 1 - 100;
            assert(stop >= 48);
            assert(!monitor_live_process(&live, b));
            break;
        }
    }
    c->total++;
    c->stopped += stop != 0;
    if (stop > c->worst)
        c->worst = stop;
}

static void sweep_set(const unsigned *tones, unsigned count, unsigned first_phase, int delta) {
    const unsigned noise[] = {0, 3, 5, 8, 10, 15, 20};
    for (unsigned i = 0; i < sizeof noise / sizeof noise[0]; i++) {
        struct counts c = {0};
        for (unsigned f = 0; f < count; f++)
            for (int sweep = -delta; sweep <= delta; sweep += delta)
                for (unsigned phase = first_phase; phase < first_phase + 8; phase++)
                    probe(&c, tones[f], sweep, noise[i], phase);
        fprintf(stderr, "sweep %d Hz noise %u%% stopped %u/%u worst %u half-blocks\n", delta,
                noise[i], c.stopped, c.total, c.worst);
        if (noise[i] <= 5)
            assert(c.stopped == c.total);
#ifdef KOZA_MONITOR_TONE_NOISE
        assert(c.stopped == c.total && c.worst <= 56);
#endif
    }
}

#ifdef KOZA_MONITOR_TONE_NOISE
static void check_history(unsigned gap) {
    struct monitor_live s = {0};
    // Warm up past the 20 ms fade. Separate 23 hits and a final hit by
    // four or five misses to exercise the exact expiry boundary.
    for (unsigned ms = 0; ms < 100; ms++) {
        bool hit = (ms >= 40 && ms < 63) || ms == 63 + gap;
        for (unsigned half = 0; half < 2; half++) {
            struct stereo b[MONITOR_FRAMES] = {0};
            if (hit)
                for (unsigned j = 0; j < MONITOR_FRAMES; j++) {
                    int16_t x = j % 4 == 1 ? 512 : j % 4 == 3 ? -512 : 0;
                    b[j] = (struct stereo){x, x};
                }
            if (!monitor_live_process(&s, b)) {
                assert(gap == 4 && ms == 67 && half == 1 && s.stop == LIVE_TONE);
                assert(!monitor_live_process(&s, b));
                return;
            }
        }
        if (ms == 68)
            assert(s.tonal_ms == 23);
    }
    assert(gap == 5 && !s.tonal_ms);
}
#endif

int main(void) {
#ifdef KOZA_MONITOR_TONE_NOISE
    check_history(4);
    check_history(5);
#endif
    const unsigned tones[] = {1500, 2317, 4000, 4500, 7980, 12000, 18000};
    const unsigned other[] = {1703, 2087, 3029, 5555, 6701, 9123, 10800, 14113, 16127};
    sweep_set(tones, sizeof tones / sizeof tones[0], 0, 300);
    sweep_set(other, sizeof other / sizeof other[0], 8, 500);
}
