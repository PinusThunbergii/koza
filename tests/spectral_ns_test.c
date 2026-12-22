#include "spectral_ns.h"
#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

enum { RATE = 48000, SECONDS = 6, LEN = RATE * SECONDS };
static const double FS = RATE;
static int16_t clean[LEN], noisy[LEN], out[LEN];
static struct sns s;

static unsigned seed = 12345;
static double noise_sample(void) { // roughly Gaussian, unit variance
    double sum = 0;
    for (int i = 0; i < 12; i++) {
        seed = seed * 1103515245u + 12345u;
        sum += (double)(seed >> 8 & 0xffff) / 65536.0;
    }
    return sum - 6.0;
}

static void run(float floor) {
    sns_init(&s, floor);
    for (unsigned i = 0; i + SNS_HOP <= LEN; i += SNS_HOP)
        sns_block(&s, noisy + i, out + i);
}

// rms of a[from..to) against b delayed by SNS_HOP (b == NULL: plain rms).
static double rms(const int16_t *a, const int16_t *b, unsigned from, unsigned to) {
    double e = 0;
    for (unsigned i = from; i < to; i++) {
        const double d = a[i] - (b ? b[i - SNS_HOP] : 0);
        e += d * d;
    }
    return sqrt(e / (to - from));
}
static double db(double x) {
    return 20.0 * log10(x);
}

// Speech-like bursts: a 160 Hz voice with harmonics, 0.6 s on, 0.6 s off.
static bool voiced(unsigned i) {
    return i % (RATE * 6 / 5) < RATE * 3 / 5;
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    for (unsigned i = 0; i < LEN; i++) {
        double v = 0;
        if (voiced(i)) {
            const double t = (double)(i % (RATE * 6 / 5)) / FS;
            const double env = sin(3.141592653589793 * t / 0.6);
            for (int h = 1; h <= 12; h++)
                v += 3000.0 / h * sin(6.283185307179586 * 160.0 * h * i / FS + h);
            v *= env;
        }
        clean[i] = (int16_t)lrint(v);
        noisy[i] = (int16_t)lrint(v + 300.0 * noise_sample());
    }

    // A floor of 1 passes the input through, one block late.
    run(1.0f);
    const double through = rms(out, noisy, SNS_HOP, LEN);
    printf("pass-through: error %.3f LSB rms\n", through);
    assert(through < 0.6);

    run(0.25f);
    // Pauses after the first second: 0.6..1.2 s in each 1.2 s cycle.
    double in_pause = 0, out_pause = 0, err_in = 0, err_out = 0, voice = 0, voice_out = 0;
    for (unsigned i = RATE * 6 / 5; i < LEN; i++) {
        const unsigned j = i - SNS_HOP; // input time of out[i]
        const double c = clean[j], n = noisy[j], o = out[i];
        const unsigned phase = j % (RATE * 6 / 5);
        if (!voiced(j) && phase > RATE * 3 / 5 + RATE / 20) {
            in_pause += n * n;
            out_pause += o * o;
        } else if (voiced(j) && phase > RATE / 10 && phase < RATE / 2) {
            err_in += (n - c) * (n - c);
            err_out += (o - c) * (o - c);
            voice += c * c;
            voice_out += o * o;
        }
    }
    const double pause_cut = db(sqrt(out_pause / in_pause));
    const double snr_in = db(sqrt(voice / err_in)), snr_out = db(sqrt(voice / err_out));
    const double level = db(sqrt(voice_out / voice));
    printf("pauses: %.1f dB; voice SNR %.1f -> %.1f dB; voice level %+.2f dB\n", pause_cut, snr_in,
           snr_out, level);
    assert(pause_cut < -10.0);
    assert(snr_out > snr_in + 3.0);
    assert(fabs(level) < 1.0);

    // Speech over only the converter's own noise (3 LSB) is not damaged.
    for (unsigned i = 0; i < LEN; i++)
        noisy[i] = (int16_t)lrint(clean[i] + 3.0 * noise_sample());
    run(0.25f);
    const double damage = db(rms(out, noisy, RATE, LEN) / rms(clean, NULL, RATE, LEN));
    printf("clean input: error %.1f dB below the signal\n", damage);
    assert(damage < -25.0);

    // A loud input does not overflow.
    for (unsigned i = 0; i < LEN; i++)
        noisy[i] = (int16_t)(i % 96 < 48 ? 32767 : -32768);
    run(0.25f);
    // Noise that jumps by 20 dB is followed within a few seconds.
    for (unsigned i = 0; i < LEN; i++)
        noisy[i] = (int16_t)lrint((i < RATE ? 30.0 : 300.0) * noise_sample());
    run(0.25f);
    const double late =
        db(rms(out, NULL, LEN - 2 * RATE, LEN) / rms(noisy, NULL, LEN - 2 * RATE, LEN));
    printf("noise 20 dB louder: %.1f dB in the last two seconds\n", late);
    assert(late < -10.0);

    // A steady tone over noise is kept at first and fades as steady noise
    // would after a few seconds.
    for (unsigned i = 0; i < LEN; i++)
        noisy[i] =
            (int16_t)lrint((i >= RATE ? 3000.0 * sin(6.283185307179586 * 1000.0 * i / FS) : 0) +
                           300.0 * noise_sample());
    run(0.25f);
    const double first =
        db(rms(out, NULL, RATE + SNS_HOP, 2 * RATE) / rms(noisy, NULL, RATE, 2 * RATE));
    const double after = db(rms(out, NULL, 5 * RATE, LEN) / rms(noisy, NULL, 5 * RATE, LEN));
    printf("steady tone: %+.1f dB in its first second, %+.1f dB after 4 s\n", first, after);
    assert(first > -1.0);
    assert(after < -10.0);
    // Step by step gives the same output as whole blocks, in SNS_STEPS steps.
    static int16_t whole[LEN];
    for (unsigned i = 0; i < LEN; i++)
        noisy[i] = (int16_t)lrint(clean[i] + 300.0 * noise_sample());
    run(0.25f);
    for (unsigned i = 0; i < LEN; i++)
        whole[i] = out[i];
    sns_init(&s, 0.25f);
    for (unsigned i = 0; i + SNS_HOP <= LEN; i += SNS_HOP) {
        sns_push(&s, noisy + i);
        unsigned steps = 1;
        while (!sns_step(&s))
            ++steps;
        assert(steps == SNS_STEPS);
        assert(!sns_step(&s));
        for (unsigned j = 0; j < SNS_HOP; j++)
            assert(s.out[j] == whole[i + j]);
    }
    puts("steps: same output as whole blocks");
    fflush(stdout);
    puts("PASS spectral_ns: pass-through, noise cut in pauses, speech kept");
    return 0;
}
