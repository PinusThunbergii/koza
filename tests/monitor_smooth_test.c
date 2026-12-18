#include "monitor.h"
#include "monitor_live.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

// One low-frequency cycle spans several gain decisions. Fit a sine with
// free phase and DC offset over 72 full cycles after startup. This catches
// early truncation and gain changes within each cycle independently of level.
static double distortion(int peak, double *rms) {
    struct monitor state = {0};
    struct monitor_live live = {0};
    struct stereo slots[MONITOR_SLOTS][PCM_BLOCK] = {0};
    const double step = 6.283185307179586 * 180 / 48000;
    double energy = 0, total = 0, re = 0, im = 0;
    unsigned count = 0;
    for (unsigned ms = 0; ms < 500; ms++) {
        monitor_sample mic[PCM_BLOCK];
        for (unsigned i = 0; i < PCM_BLOCK; i++) {
            int32_t raw = (int32_t)lround(peak * sin(step * (ms * PCM_BLOCK + i)));
            mic[i] = raw;
        }
        struct stereo *b = slots[(ms + 2) % MONITOR_SLOTS];
        memset(b, 0, sizeof slots[0]);
        assert(monitor_render(&state, ms, ms + 1, mic, slots, true));
        assert(monitor_live_process(&live, b));
        if (ms < 100)
            continue;
        for (unsigned i = 0; i < PCM_BLOCK; i++) {
            double x = b[i].left;
            assert(x == b[i].right && fabs(x) <= 6912);
            double t = step * (ms * PCM_BLOCK + i);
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

static void check_input(void) {
    struct monitor state = {0};
    struct monitor_live live = {0};
    struct stereo slots[MONITOR_SLOTS][PCM_BLOCK] = {0};
    monitor_sample mic[PCM_BLOCK] = {0};
    for (unsigned i = 0; i < 50; i++) {
        assert(monitor_render(&state, i, i + 1, mic, slots, true));
        assert(monitor_live_process(&live, slots[(i + 2) % MONITOR_SLOTS]));
    }
    // All these positive values would have disappeared after a four-bit shift.
    mic[7] = 12;
    assert(monitor_render(&state, 50, 51, mic, slots, true));
    assert(monitor_live_process(&live, slots[0]));
    assert(slots[0][7].left > 0 && slots[0][7].left == slots[0][7].right);
    mic[7] = -524288;
    assert(monitor_render(&state, 51, 52, mic, slots, true));
    assert(!monitor_live_process(&live, slots[1]) && live.stop == LIVE_INPUT);
    for (unsigned i = 0; i < PCM_BLOCK; i++)
        assert(!slots[1][i].left && !slots[1][i].right);
    mic[7] = 524288;
    assert(!monitor_render(&state, 52, 53, mic, slots, true));
    assert(state.fault);
    mic[7] = 0;
    assert(!monitor_render(&state, 52, 53, mic, slots, true));
    assert(!monitor_live_process(&live, slots[0]) && live.stop == LIVE_INPUT);
}

static void check_limits(void) {
    struct monitor_live live = {0};
    struct stereo b[PCM_BLOCK];
    // Sweep the full staging range, including isolated peaks. Alternate
    // loud and quiet blocks so the sustained-level stop stays inactive.
    for (unsigned k = 0; k < 16384; k++) {
        for (unsigned i = 0; i < PCM_BLOCK; i++) {
            int16_t v = (int16_t)(k % 2 == 0 || i == 7 ? k : 1);
            b[i] = (struct stereo){v, v};
        }
        assert(monitor_live_process(&live, b));
        unsigned energy = 0;
        for (unsigned i = 0; i < PCM_BLOCK; i++) {
            int x = b[i].left;
            assert(x == b[i].right && x >= -6912 && x <= 6912);
            energy += (unsigned)(x * x);
        }
        assert(energy <= 2304u * 2304 * PCM_BLOCK);
        if (k == 8191)
            live = (struct monitor_live){0};
    }
    b[3] = (struct stereo){1, 2};
    assert(!monitor_live_process(&live, b) && live.stop == LIVE_INPUT);
}

int main(void) {
    check_input();
    check_limits();
    double weak, strong;
    double a = distortion(192, &weak);
    double b = distortion(720, &strong);
    fprintf(stderr, "180 Hz, weak RMS %.1f residual %.3f%%, strong RMS %.1f residual %.3f%%\n",
            weak, 100 * a, strong, 100 * b);
    return !(a < 0.01 && b < 0.01 && weak > 1200 && strong > 1500);
}
