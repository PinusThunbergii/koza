#include "../core/mic_filter.h"
#include <assert.h>
#include <complex.h>
#include <math.h>
#include <stdio.h>

static const double FS = 48000, Q27 = 134217728.0, PI = 3.14159265358979323846;

// RBJ cookbook stage in the codec's order.
static void stage(double b0, double b1, double b2, double a0, double a1, double a2,
                  int32_t out[5]) {
    const double c[5] = {-a1 / a0, -a2 / a0, b1 / a0, b2 / a0, b0 / a0};
    for (int i = 0; i < 5; i++)
        out[i] = (int32_t)lround(c[i] * Q27);
}

static double response_db(double f) {
    const double complex z = cexp(-I * 2 * PI * f / FS);
    double complex h = 1;
    for (int s = 0; s < MIC_FILTER_STAGES; s++) {
        const int32_t *c = mic_filter[s];
        h *= (c[4] + c[2] * z + c[3] * z * z) / (Q27 - c[0] * z - c[1] * z * z);
    }
    return 20 * log10(cabs(h));
}

int main(void) {
    int32_t want[5];
    const double w = 2 * PI * 80 / FS, al = sin(w) / (2 / sqrt(2.0)), c = cos(w);
    stage((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al, want);
    for (int i = 0; i < 5; i++)
        assert(want[i] == mic_filter[0][i]);
    for (int n = 1; n <= 3; n++) {
        const double wn = 2 * PI * 50 * n / FS, an = sin(wn) / 10;
        stage(1, -2 * cos(wn), 1, 1 + an, -2 * cos(wn), 1 - an, want);
        for (int i = 0; i < 5; i++)
            assert(want[i] == mic_filter[n][i]);
    }
    for (int s = 0; s < MIC_FILTER_STAGES; s++) {
        // Stable: both poles inside the unit circle (a2 < 1, |a1| < 1 + a2).
        const double a1 = -mic_filter[s][0] / Q27, a2 = -mic_filter[s][1] / Q27;
        assert(a2 < 1 && fabs(a1) < 1 + a2);
    }
    // The mains lines, allowing 50 +/- 0.2 Hz, and the voice band.
    for (int n = 1; n <= 3; n++) {
        assert(response_db(50.0 * n) < -60);
        assert(response_db((50.0 - 0.2) * n) < -25 && response_db((50.0 + 0.2) * n) < -25);
    }
    assert(response_db(20) < -20);
    assert(response_db(200) > -1);
    for (double f = 300; f <= 20000; f *= 1.1)
        assert(fabs(response_db(f)) < 0.2);
    puts("PASS mic_filter: 80 Hz high-pass and 50/100/150 Hz notches, flat above 300 Hz");
    return 0;
}
