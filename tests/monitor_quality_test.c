#include "monitor.h"
#include "monitor_live.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

// One low-frequency cycle spans several gain decisions. Fit a sine with
// free phase and DC offset over full cycles after startup. This catches
// early truncation and gain changes within each cycle independently of level.
static double distortion(unsigned hz, int peak, double *rms) {
    struct monitor state = {0};
    struct monitor_live live = {0};
    struct stereo slots[MONITOR_SLOTS][MONITOR_FRAMES] = {0};
    const double step = 6.283185307179586 * hz / 48000;
    double energy = 0, total = 0, re = 0, im = 0;
    unsigned count = 0;
    for (unsigned block = 0; block < 500 * MONITOR_BLOCKS_PER_MS; block++) {
        monitor_sample mic[MONITOR_FRAMES];
        for (unsigned i = 0; i < MONITOR_FRAMES; i++) {
            int32_t raw = (int32_t)lround(peak * sin(step * (block * MONITOR_FRAMES + i)));
#ifdef KOZA_MONITOR_FAST
            // Fast receives only the high 16 bits of the same signed input.
            mic[i] = (int16_t)floor(raw / 16.0);
#else
            mic[i] = raw;
#endif
        }
        struct stereo *b = slots[(block + 2) % MONITOR_SLOTS];
        memset(b, 0, sizeof slots[0]);
        assert(monitor_render(&state, block, block + 1, mic, slots, true));
        assert(monitor_live_process(&live, b));
        if (block < 100 * MONITOR_BLOCKS_PER_MS)
            continue;
        for (unsigned i = 0; i < MONITOR_FRAMES; i++) {
            double x = b[i].left;
            assert(x == b[i].right && fabs(x) <= 6912);
            double t = step * (block * MONITOR_FRAMES + i);
            energy += x * x;
            total += x;
            re += x * cos(t);
            im += x * sin(t);
            count++;
        }
    }
    double fundamental = 2 * (re * re + im * im) / count;
    double residual = energy - total * total / count - fundamental;
    assert(fundamental > 0 && residual >= 0);
    *rms = sqrt(energy / count);
    return sqrt(residual / fundamental);
}

int main(void) {
    double worst_weak = 0, worst_strong = 0;
    unsigned weak_at = 0, strong_at = 0;
    for (unsigned hz = 85; hz <= 285; hz += 5) {
        double weak, strong;
        double a = distortion(hz, 192, &weak);
        double b = distortion(hz, 720, &strong);
        if (a > worst_weak) {
            worst_weak = a;
            weak_at = hz;
        }
        if (b > worst_strong) {
            worst_strong = b;
            strong_at = hz;
        }
        if (hz == 180) {
            fprintf(stderr,
                    "%u Hz, weak RMS %.1f residual %.3f%%, strong RMS %.1f residual %.3f%%\n", hz,
                    weak, 100 * a, strong, 100 * b);
#ifdef KOZA_MONITOR_SMOOTH
            assert(weak > 1200 && strong > 1500);
#endif
        }
        assert(weak > 0 && strong > weak);
    }
    fprintf(stderr, "Worst residual, weak %.3f%% at %u Hz, strong %.3f%% at %u Hz\n",
            100 * worst_weak, weak_at, 100 * worst_strong, strong_at);
#ifdef KOZA_MONITOR_SMOOTH
    return !(worst_weak < 0.01 && worst_strong < 0.01);
#else
    return 0;
#endif
}
