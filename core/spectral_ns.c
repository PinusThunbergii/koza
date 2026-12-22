#include "spectral_ns.h"

// Per frame (one SNS_HOP block, 5 ms at 48 kHz).
#define SMOOTH 0.7f      // weight of the previous smoothed power
#define RISE 1.0023f     // noise floor rise, about 2 dB/s
#define CATCH_UP 1.0116f // rise after STALE frames with no new minimum, about 10 dB/s
#define STALE 200u       // 1 s
#define BIAS 2.0f        // the tracked minimum sits below the noise mean
#define PRIOR 0.96f      // decision-directed weight
#define WARMUP 20u       // frames that set the noise floor from the input

static float sine_half_turn(unsigned k, unsigned n) { // sin(pi k / n), k <= n
    const double x = 3.141592653589793 * (double)k / (double)n;
    double term = x, sum = 0.0;
    for (int i = 1; i < 30; i += 2) {
        sum += term;
        term *= -x * x / (double)((i + 1) * (i + 2));
    }
    return (float)sum;
}

void sns_reset(struct sns *s) {
    for (unsigned i = 0; i < SNS_HOP; i++)
        s->last[i] = s->overlap[i] = 0.0f;
    for (unsigned k = 0; k < RFFT_BINS; k++) {
        s->smooth[k] = s->noise[k] = s->prior[k] = 0.0f;
        s->since[k] = 0;
    }
    s->frames = 0;
    s->step = 0;
}

void sns_init(struct sns *s, float floor) {
    rfft_init(&s->fft);
    // Periodic square-root Hann of length SNS_WINDOW: w[n] = sin(pi n / W).
    // w^2 of two frames half a window apart sums to 1.
    for (unsigned i = 0; i < SNS_HOP; i++)
        s->window[i] = sine_half_turn(i, SNS_WINDOW);
    s->floor = floor < 0.0f ? 0.0f : floor > 1.0f ? 1.0f : floor;
    sns_reset(s);
}

static float gain_for(struct sns *s, unsigned k, float power) {
    float smooth = s->smooth[k], noise = s->noise[k];
    if (s->frames == 0) {
        smooth = power;
        noise = power;
    } else {
        smooth = SMOOTH * smooth + (1.0f - SMOOTH) * power;
        if (s->frames < WARMUP) // the start is taken as noise
            noise = noise + (smooth - noise) / (float)(s->frames + 1u);
        else if (smooth < noise) {
            noise = smooth;
            s->since[k] = 0;
        } else if (s->since[k] < STALE) {
            noise *= RISE;
            ++s->since[k];
        } else {
            noise *= CATCH_UP;
        }
    }
    if (noise < 1.0f) // digital silence must not pin the floor at zero
        noise = 1.0f;
    s->smooth[k] = smooth;
    s->noise[k] = noise;
    if (s->floor >= 1.0f)
        return 1.0f;
    const float snr = power / (BIAS * noise);
    const float instant = snr > 1.0f ? snr - 1.0f : 0.0f;
    const float prior = PRIOR * s->prior[k] + (1.0f - PRIOR) * instant;
    float gain = prior / (1.0f + prior);
    if (gain < s->floor)
        gain = s->floor;
    s->prior[k] = gain * gain * snr;
    return gain;
}

// The window's second half: w[SNS_HOP + i] = sin(pi (SNS_HOP + i) / W)
// = sin(pi (SNS_HOP - i) / W).
static float rising_tail(const struct sns *s, unsigned i) {
    return i == 0 ? 1.0f : s->window[SNS_HOP - i];
}

enum {
    GAIN_PARTS = 4,
    GAIN_CHUNK = (RFFT_BINS + GAIN_PARTS - 1) / GAIN_PARTS,
    FIRST_GAIN = RFFT_FORWARD_PARTS,
    FIRST_INVERSE = FIRST_GAIN + GAIN_PARTS,
    LAST_STEP = FIRST_INVERSE + RFFT_INVERSE_PARTS, // overlap-add and output
};

void sns_push(struct sns *s, const int16_t in[SNS_HOP]) {
    float *x = s->frame;
    for (unsigned i = 0; i < SNS_HOP; i++) {
        const float now = (float)in[i];
        x[i] = s->last[i] * s->window[i];
        x[SNS_HOP + i] = now * rising_tail(s, i);
        s->last[i] = now;
    }
    for (unsigned i = SNS_WINDOW; i < RFFT_N; i++)
        x[i] = 0.0f;
    s->step = 1;
}

bool sns_step(struct sns *s) {
    if (!s->step)
        return false;
    const unsigned at = s->step - 1u;
    float *x = s->frame;
    if (at < FIRST_GAIN) {
        rfft_forward_part(&s->fft, at, x, s->spec);
    } else if (at < FIRST_INVERSE) {
        const unsigned from = (at - FIRST_GAIN) * GAIN_CHUNK;
        const unsigned to = from + GAIN_CHUNK < RFFT_BINS ? from + GAIN_CHUNK : RFFT_BINS;
        for (unsigned k = from; k < to; k++) {
            float *b = s->spec + 2 * k;
            const float g = gain_for(s, k, b[0] * b[0] + b[1] * b[1]);
            b[0] *= g;
            b[1] *= g;
        }
        if (to == RFFT_BINS)
            ++s->frames;
    } else if (at < LAST_STEP) {
        rfft_inverse_part(&s->fft, at - FIRST_INVERSE, s->spec, x);
    } else {
        // Synthesis window and overlap-add; the padding tail is dropped.
        for (unsigned i = 0; i < SNS_HOP; i++) {
            float y = s->overlap[i] + x[i] * s->window[i];
            y = y > 32767.0f ? 32767.0f : y < -32768.0f ? -32768.0f : y;
            s->out[i] = (int16_t)(y < 0.0f ? y - 0.5f : y + 0.5f);
            s->overlap[i] = x[SNS_HOP + i] * rising_tail(s, i);
        }
        s->step = 0;
        return true;
    }
    ++s->step;
    return false;
}

void sns_block(struct sns *s, const int16_t in[SNS_HOP], int16_t out[SNS_HOP]) {
    sns_push(s, in);
    while (!sns_step(s)) {
    }
    for (unsigned i = 0; i < SNS_HOP; i++)
        out[i] = s->out[i];
}
