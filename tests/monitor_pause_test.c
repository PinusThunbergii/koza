#include "monitor.h"
#include "monitor_live.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

struct bin {
    double input, output;
    unsigned frames;
};

static double rms(const struct bin *b, double energy) {
    assert(b->frames);
    return sqrt(energy / b->frames);
}

// Identical background in both passes. Taper the last 5 ms of the burst.
static void measure(bool burst, struct bin bins[4]) {
    struct monitor state = {0};
    struct monitor_live live = {0};
    struct stereo slots[MONITOR_SLOTS][MONITOR_FRAMES] = {0};
    uint32_t seed = 73;
    for (unsigned n = 0; n < 600; n++) {
        unsigned ms = n / 2;
        monitor_sample mic[MONITOR_FRAMES];
        for (unsigned j = 0; j < MONITOR_FRAMES; j++) {
            seed = 1664525u * seed + 1013904223u;
            mic[j] = (int32_t)(seed >> 27) - 16;
            if (burst && ms >= 100 && ms < 200) {
                unsigned i = (n - 200) * MONITOR_FRAMES + j;
                double fade = i < 4560 ? 1.0 : (4800 - i) / 240.0;
                mic[j] += (int32_t)lround(192 * fade * sin(6.283185307179586 * i / 240));
            }
        }
        assert(monitor_render(&state, n, n + 1, mic, slots, true));
        struct stereo *b = slots[(n + MONITOR_DELAY_BLOCKS) % MONITOR_SLOTS];
        assert(monitor_live_process(&live, b));
        if (ms < 200)
            continue;
        struct bin *bin = &bins[ms < 205 ? 0 : ms < 210 ? 1 : ms < 230 ? 2 : 3];
        for (unsigned j = 0; j < MONITOR_FRAMES; j++) {
            bin->frames++;
            bin->input += mic[j] * mic[j];
            bin->output += b[j].left * b[j].left;
        }
    }
}

int main(void) {
    struct bin idle[4] = {0}, speech[4] = {0};
    measure(false, idle);
    measure(true, speech);
    for (unsigned i = 0; i < 4; i++) {
        assert(idle[i].frames == speech[i].frames && idle[i].input == speech[i].input);
        double base = rms(&idle[i], idle[i].output), after = rms(&speech[i], speech[i].output);
        fprintf(stderr, "pause %u idle %.2f after %.2f ratio %.2f\n", i, base, after, after / base);
        assert(base > 0 && after < 250);
#ifdef KOZA_MONITOR_SHORT_RELEASE
        if (i == 1)
            assert(after < 5 * base);
        if (i == 2)
            assert(after < 1.1 * base);
#endif
        if (i == 3)
            assert(after < base * 1.1);
    }
}
