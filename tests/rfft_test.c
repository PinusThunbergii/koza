#include "rfft.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static const double N = RFFT_N;
static struct rfft t;
static float x[RFFT_N], keep[RFFT_N], spec[2 * RFFT_BINS];

int main(void) {
    rfft_init(&t);
    unsigned seed = 7;
    for (unsigned n = 0; n < RFFT_N; n++) {
        seed = seed * 1103515245u + 12345u;
        keep[n] = x[n] = (float)((int)(seed >> 16 & 0xffff) - 32768) / 32768.0f +
                         0.5f * (float)cos(6.283185307 * 37.0 * n / N);
    }
    rfft_forward(&t, x, spec);
    // Against a direct DFT in double.
    double worst = 0, peak = 0;
    for (unsigned k = 0; k < RFFT_BINS; k++) {
        double re = 0, im = 0;
        for (unsigned n = 0; n < RFFT_N; n++) {
            re += keep[n] * cos(6.283185307179586 * k * n / N);
            im -= keep[n] * sin(6.283185307179586 * k * n / N);
        }
        const double e = hypot(spec[2 * k] - re, spec[2 * k + 1] - im);
        worst = e > worst ? e : worst;
        peak = hypot(re, im) > peak ? hypot(re, im) : peak;
    }
    printf("forward: worst error %.2e of peak %.1f\n", worst, peak);
    assert(worst < 1e-5 * peak);
    // Round trip.
    rfft_inverse(&t, spec, x);
    double back = 0;
    for (unsigned n = 0; n < RFFT_N; n++)
        back = fabs(x[n] - keep[n]) > back ? fabs(x[n] - keep[n]) : back;
    printf("round trip: worst error %.2e\n", back);
    assert(back < 1e-5);
    puts("PASS rfft: 512-point real FFT matches a direct DFT, inverse restores the input");
    return 0;
}
