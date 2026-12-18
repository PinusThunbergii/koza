#include "monitor.h"
#include "monitor_live.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

// Zero frequency selects a five-harmonic mixture with a 200 Hz fundamental.
static unsigned trial(unsigned hz, unsigned phase) {
    struct monitor state = {0};
    struct monitor_live live = {0};
    struct stereo slots[MONITOR_SLOTS][MONITOR_FRAMES] = {0};
    unsigned longest = 0;
    for (unsigned n = 0; n < 300; n++) {
        monitor_sample mic[MONITOR_FRAMES] = {0};
        for (unsigned j = 0; n >= 100 && j < MONITOR_FRAMES; j++) {
            double t = 6.283185307179586 * (n * MONITOR_FRAMES + j) / 48000;
            double v = hz ? sin(hz * t + 0.3 * phase)
                          : sin(200 * t) + sin(600 * t) + sin(1200 * t) +
                                sin(1800 * t + 0.3 * phase) + sin(2400 * t + 0.2);
            mic[j] = (int32_t)lround(v * (hz ? 220 : 120));
        }
        assert(monitor_render(&state, n, n + 1, mic, slots, true));
        struct stereo *b = slots[(n + MONITOR_DELAY_BLOCKS) % MONITOR_SLOTS];
        if (!monitor_live_process(&live, b)) {
            assert(live.stop == LIVE_TONE);
            for (unsigned i = 0; i < MONITOR_FRAMES; i++)
                assert(!b[i].left && !b[i].right);
            assert(!monitor_live_process(&live, b));
            return n + 1 - 100;
        }
        if (live.original_ms > longest)
            longest = live.original_ms;
    }
    assert(hz || longest >= 24);
    return 0;
}
int main(void) {
    unsigned false_stops = 0;
    for (unsigned i = 0; i < 20; i++)
        false_stops += trial(0, i) != 0;
    fprintf(stderr, "Mixture stops %u/20\n", false_stops);
    assert(!false_stops);
    const unsigned frequencies[] = {1500, 2317, 4000, 4500, 7980, 12000, 18000};
    for (unsigned i = 0; i < sizeof frequencies / sizeof frequencies[0]; i++)
        for (unsigned p = 0; p < 20; p++) {
            unsigned blocks = trial(frequencies[i], p);
            assert(blocks >= 48 && blocks <= 56);
        }
}
