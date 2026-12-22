#include "rfft.h"

enum { M = RFFT_N / 2 }; // complex points

// cos and sin of 2 pi k / n, k / n below 1, by a Taylor series in double;
// used only at init, so no maths library is needed.
static void unit(unsigned k, unsigned n, float *c, float *s) {
    const double x = 6.283185307179586 * (double)k / (double)n;
    double term = x, sine = 0.0, cosine = 0.0, t2 = 1.0;
    for (int i = 1; i < 30; i += 2) {
        sine += term;
        term *= -x * x / (double)((i + 1) * (i + 2));
    }
    for (int i = 0; i < 30; i += 2) {
        cosine += t2;
        t2 *= -x * x / (double)((i + 1) * (i + 2));
    }
    *c = (float)cosine;
    *s = (float)sine;
}

void rfft_init(struct rfft *t) {
    float *w = t->stage;
    for (unsigned len = M; len >= 16; len /= 4) {
        const unsigned q = len / 4;
        for (unsigned k = 0; k < q; k++)
            for (unsigned m = 1; m <= 3; m++) {
                float c, s;
                unit(m * k, len, &c, &s);
                *w++ = c;
                *w++ = -s; // e^(-i ...)
            }
    }
    for (unsigned k = 0; k < 128; k++) {
        float c, s;
        unit(k, RFFT_N, &c, &s);
        t->split[2 * k] = c;
        t->split[2 * k + 1] = -s;
    }
}

// Radix-4 decimation in frequency, forward (e^-i), in place on M points
// stored re, im; the result is in base-4 digit-reversed order.
static void radix4(const float *w, float *z) {
    for (unsigned len = M; len >= 16; len /= 4) {
        const unsigned q = len / 4;
        for (unsigned j = 0; j < M; j += len) {
            const float *tw = w;
            for (unsigned k = 0; k < q; k++, tw += 6) {
                float *a = z + 2 * (j + k), *b = a + 2 * q, *c = b + 2 * q, *d = c + 2 * q;
                const float t0r = a[0] + c[0], t0i = a[1] + c[1];
                const float t1r = a[0] - c[0], t1i = a[1] - c[1];
                const float t2r = b[0] + d[0], t2i = b[1] + d[1];
                const float t3r = b[1] - d[1], t3i = d[0] - b[0]; // (b - d) * -i
                a[0] = t0r + t2r;
                a[1] = t0i + t2i;
                const float y1r = t1r + t3r, y1i = t1i + t3i;
                const float y2r = t0r - t2r, y2i = t0i - t2i;
                const float y3r = t1r - t3r, y3i = t1i - t3i;
                b[0] = y1r * tw[0] - y1i * tw[1];
                b[1] = y1r * tw[1] + y1i * tw[0];
                c[0] = y2r * tw[2] - y2i * tw[3];
                c[1] = y2r * tw[3] + y2i * tw[2];
                d[0] = y3r * tw[4] - y3i * tw[5];
                d[1] = y3r * tw[5] + y3i * tw[4];
            }
        }
        w += 6 * q;
    }
    // The last stage, L = 4: no twiddles.
    for (float *a = z; a < z + 2 * M; a += 8) {
        float *b = a + 2, *c = a + 4, *d = a + 6;
        const float t0r = a[0] + c[0], t0i = a[1] + c[1];
        const float t1r = a[0] - c[0], t1i = a[1] - c[1];
        const float t2r = b[0] + d[0], t2i = b[1] + d[1];
        const float t3r = b[1] - d[1], t3i = d[0] - b[0];
        a[0] = t0r + t2r;
        a[1] = t0i + t2i;
        b[0] = t1r + t3r;
        b[1] = t1i + t3i;
        c[0] = t0r - t2r;
        c[1] = t0i - t2i;
        d[0] = t1r - t3r;
        d[1] = t1i - t3i;
    }
}

static unsigned digit_reverse(unsigned i) { // four base-4 digits
    return (i & 3u) << 6 | (i & 12u) << 2 | (i & 48u) >> 2 | (i & 192u) >> 6;
}

// Complex FFT of M points in natural order.
static void cfft(const struct rfft *t, float *z) {
    radix4(t->stage, z);
    for (unsigned i = 0; i < M; i++) {
        const unsigned r = digit_reverse(i);
        if (r > i) {
            const float re = z[2 * i], im = z[2 * i + 1];
            z[2 * i] = z[2 * r];
            z[2 * i + 1] = z[2 * r + 1];
            z[2 * r] = re;
            z[2 * r + 1] = im;
        }
    }
}

// The real spectrum's twiddle for bin k in 0..256 (e^(-2 pi i k / 512)).
static void split_twiddle(const struct rfft *t, unsigned k, float *c, float *s) {
    if (k < 128) {
        *c = t->split[2 * k];
        *s = t->split[2 * k + 1];
    } else { // e^(-i pi/2) * e^(-2 pi i (k - 128) / 512)
        const float c0 = t->split[2 * (k - 128)], s0 = t->split[2 * (k - 128) + 1];
        *c = s0;
        *s = -c0;
    }
}

void rfft_forward(const struct rfft *t, float x[RFFT_N], float spec[2 * RFFT_BINS]) {
    cfft(t, x);
    const float *z = x;
    // spec[k] = (Z[k] + conj Z[M-k]) / 2 - i W^k (Z[k] - conj Z[M-k]) / 2
    spec[0] = z[0] + z[1];
    spec[1] = 0.0f;
    spec[2 * M] = z[0] - z[1];
    spec[2 * M + 1] = 0.0f;
    for (unsigned k = 1; k < M; k++) {
        const float zr = z[2 * k], zi = z[2 * k + 1];
        const float nr = z[2 * (M - k)], ni = -z[2 * (M - k) + 1]; // conj Z[M-k]
        const float er = 0.5f * (zr + nr), ei = 0.5f * (zi + ni);
        const float odr = 0.5f * (zr - nr), oi = 0.5f * (zi - ni);
        float c, s;
        split_twiddle(t, k, &c, &s);
        // -i * W * o = -i * (c + i s)(or + i oi)
        const float wr = c * odr - s * oi, wi = c * oi + s * odr;
        spec[2 * k] = er + wi;
        spec[2 * k + 1] = ei - wr;
    }
}

void rfft_inverse(const struct rfft *t, float spec[2 * RFFT_BINS], float x[RFFT_N]) {
    // Undo the split: Z[k] = E + O with E = (spec[k] + conj spec[M-k]) / 2 and
    // O = i conj(W^k) (spec[k] - conj spec[M-k]) / 2, so that the inverse complex
    // FFT of Z gives x[2n] + i x[2n+1]. The inverse complex FFT is done as
    // conj(FFT(conj(Z))) / M.
    for (unsigned k = 0; k < M; k++) {
        const float ar = spec[2 * k], ai = spec[2 * k + 1];
        const float br = spec[2 * (M - k)], bi = -spec[2 * (M - k) + 1]; // conj spec[M-k]
        const float er = 0.5f * (ar + br), ei = 0.5f * (ai + bi);
        const float dr = 0.5f * (ar - br), di = 0.5f * (ai - bi);
        float c, s;
        split_twiddle(t, k, &c, &s);
        // O = i * conj(W) * d, conj(W) = c - i s
        const float pr = c * dr + s * di, pi = c * di - s * dr;
        const float orr = -pi, oi = pr;
        // conj(Z) for the forward transform
        x[2 * k] = er + orr;
        x[2 * k + 1] = -(ei + oi);
    }
    cfft(t, x);
    const float scale = 1.0f / (float)M;
    for (unsigned i = 0; i < RFFT_N; i += 2) {
        x[i] *= scale;
        x[i + 1] *= -scale;
    }
}
