#include "mic_key.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static struct mic_key k;
static unsigned noise_seed = 1;

static int16_t noise(int amplitude) {
    noise_seed = noise_seed * 1103515245u + 12345u;
    return (int16_t)((int)(noise_seed >> 16 & 0x7fff) % (2 * amplitude + 1) - amplitude);
}

// Feed n samples of f(i); return how many samples the key read down.
static unsigned feed(unsigned n, int16_t (*f)(unsigned)) {
    unsigned down = 0;
    for (unsigned i = 0; i < n; i++)
        down += mic_key_sample(&k, f(i));
    return down;
}

static int16_t quiet(unsigned i) {
    (void)i;
    return noise(30);
}
// The press as recorded on T1: a jump to full scale, below 1000 after about
// 72 samples, a swing to about -9000, a tail of a few thousand, then flat.
static int16_t press(unsigned i) {
    if (i < 2)
        return noise(30);
    const double t = i - 2;
    if (t < 72)
        return (int16_t)(32767.0 * exp(-t / 20.6));
    if (t < 150)
        return (int16_t)(1000.0 - 10000.0 * (t - 72) / 78.0);
    return (int16_t)(-9000.0 * exp(-(t - 150) / 120.0) - 2600.0 * exp(-(t - 150) / 1500.0)) +
           noise(2);
}
static int16_t release(unsigned i) {
    return i < 40    ? (int16_t)(-6000 - 500 * (int)i)
           : i < 400 ? (int16_t)(-25000.0 * exp(-(double)(i - 40) / 120.0))
                     : noise(30);
}
// A loud tone and clicks that are not the key.
static int16_t loud(unsigned i) {
    return (int16_t)(30000.0 * sin(6.283 * 1000.0 * i / 48000.0));
}
// Loud music clipping the microphone: rail to rail with sharp edges.
static int16_t clipped(unsigned i) {
    const unsigned phase = i % 480; // 100 Hz
    return phase < 240 ? (int16_t)(32767 - (int)(noise(2000) + 2000))
                       : (int16_t)(-32768 + (int)(noise(2000) + 2000));
}
// A knock: one full-scale jump from quiet, ringing loud for 20 ms.
static int16_t knock(unsigned i) {
    const unsigned t = i % 24000;
    return t < 2      ? noise(30)
           : t < 1000 ? (int16_t)(30000.0 * cos(6.283 * 300.0 * (t - 2) / 48000.0))
                      : noise(30);
}
static int16_t click(unsigned i) {
    return i % 4800 == 0 ? 32767 : i % 4800 == 1 ? -32768 : noise(30);
}

int main(void) {
    assert(!feed(48000, quiet));
    // Down after the confirmation window, held while flat.
    const unsigned held = feed(48000, press);
    assert(held >= 48000 - 2 - MIC_KEY_SETTLE - 1 && held <= 48000 - 2 - MIC_KEY_SETTLE + 1 &&
           k.down);
    // The release ends it at once; the bounce does not start a new press.
    assert(feed(400, release) <= 40 && !k.down);
    assert(!feed(48000, quiet));
    // A tone at full scale, a full-scale click every 100 ms: never the key.
    assert(!feed(480000, loud));
    assert(!feed(480000, click));
    // Clipped loud music, and knocks from quiet: never the key.
    assert(!feed(480000, clipped));
    assert(!feed(48000, quiet));
    assert(!feed(480000, knock));
    // Two presses 0.5 s apart both count.
    unsigned presses = 0;
    for (unsigned n = 0; n < 2; n++) {
        presses += feed(12000, press) > 0;
        (void)feed(400, release);
        (void)feed(24000 - 400, quiet);
    }
    assert(presses == 2);
    // A press held beyond 30 s is dropped.
    (void)feed(4000, press);
    for (unsigned s = 0; s < 31 && k.down; s++)
        (void)feed(48000, quiet);
    assert(!k.down);
    puts("PASS in-line key: press, hold, release, no trigger from tones, clicks, clipped music or "
         "knocks, stuck press dropped");
    return 0;
}
