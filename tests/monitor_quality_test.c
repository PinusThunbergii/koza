#include "monitor.h"
#include "monitor_live.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

enum low_bits { SIGNAL, ZERO, NOISE };

// Vary the low four bits without changing any of the upper 16.
static monitor_sample adc(int32_t raw, enum low_bits bits, uint32_t *seed) {
    if (bits != SIGNAL)
        raw -= (int32_t)((uint32_t)raw & 15);
    if (bits == NOISE) {
        *seed = 1664525u * *seed + 1013904223u;
        raw += (int32_t)(*seed >> 28);
    }
#ifdef KOZA_MONITOR_FAST
    // Fast receives only the high 16 bits of the same signed input.
    return (int16_t)floor(raw / 16.0);
#else
    return raw;
#endif
}

static struct stereo *process(struct monitor *state, struct monitor_live *live,
                              struct stereo slots[MONITOR_SLOTS][MONITOR_FRAMES], unsigned block,
                              const monitor_sample mic[MONITOR_FRAMES]) {
    struct stereo *b = slots[(block + MONITOR_DELAY_BLOCKS) % MONITOR_SLOTS];
    memset(b, 0, sizeof slots[0]);
    assert(monitor_render(state, block, block + 1, mic, slots, true));
    assert(monitor_live_process(live, b));
    return b;
}

// One low-frequency cycle spans several gain decisions. Fit a sine with
// free phase and DC offset over full cycles after startup. This catches
// early truncation and gain changes within each cycle independently of level.
static double distortion(unsigned hz, int peak, enum low_bits bits, double *rms) {
    uint32_t seed = 73;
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
            mic[i] = adc(raw, bits, &seed);
        }
        struct stereo *b = process(&state, &live, slots, block, mic);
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

// Check gain at the onset after a pause and after it settles again.
static void burst(enum low_bits bits) {
    struct monitor state = {0};
    struct monitor_live live = {0};
    struct stereo slots[MONITOR_SLOTS][MONITOR_FRAMES] = {0};
    uint32_t seed = 73;
    double onset = 0, body = 0, idle = 0;
    for (unsigned block = 0; block < 400 * MONITOR_BLOCKS_PER_MS; block++) {
        unsigned ms = block / MONITOR_BLOCKS_PER_MS;
        monitor_sample mic[MONITOR_FRAMES];
        for (unsigned i = 0; i < MONITOR_FRAMES; i++) {
            int32_t raw = 512;
            if (ms >= 100 && ms < 300) {
                // 200 Hz plus two harmonics, about 8.5 RMS in PCM16 units.
                unsigned frame = (block * MONITOR_FRAMES + i) % 240;
                double t = 6.283185307179586 * frame / 240;
                raw += (int32_t)lround(168 * sin(t) + 84 * sin(2 * t) + 42 * sin(4 * t));
            }
            mic[i] = adc(raw, bits, &seed);
        }
        struct stereo *b = process(&state, &live, slots, block, mic);
        if (ms < 100 || ms >= 380)
            assert(live.level.gain_q8 == 256);
        for (unsigned i = 0; i < MONITOR_FRAMES; i++) {
            double x = b[i].left;
            if (ms >= 100 && ms < 120)
                onset += x * x;
            else if (ms >= 120 && ms < 300)
                body += x * x;
            else if (ms >= 380)
                idle += x * x;
        }
    }
    onset = sqrt(onset / (20 * PCM_BLOCK));
    body = sqrt(body / (180 * PCM_BLOCK));
    idle = sqrt(idle / (20 * PCM_BLOCK));
    static const char *const names[] = {"signal", "zero", "noise"};
    fprintf(stderr, "Low bits %s, RMS onset %.1f, body %.1f, idle %.1f\n", names[bits], onset, body,
            idle);
    assert(idle < 5 && onset > 0 && body > 0);
#ifdef KOZA_MONITOR_SMOOTH
    assert(onset > 1100 && body > 1200);
#endif
}

int main(void) {
    burst(SIGNAL);
    burst(ZERO);
    burst(NOISE);
    double rms;
    double coarse = distortion(180, 192, ZERO, &rms);
    double noisy = distortion(180, 192, NOISE, &rms);
    fprintf(stderr, "180 Hz, weak residual with low bits zeroed %.3f%%, random %.3f%%\n",
            100 * coarse, 100 * noisy);
#ifdef KOZA_MONITOR_SMOOTH
    assert(coarse < 0.06 && noisy < 0.06);
#endif
    double worst_weak = 0, worst_strong = 0;
    unsigned weak_at = 0, strong_at = 0;
    for (unsigned hz = 85; hz <= 285; hz += 5) {
        double weak, strong;
        double a = distortion(hz, 192, SIGNAL, &weak);
        double b = distortion(hz, 720, SIGNAL, &strong);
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
