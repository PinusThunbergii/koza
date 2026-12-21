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
// The press as recorded on T1: a jump to full scale, decaying with a time
// constant of about 92 samples, then flat.
static int16_t press(unsigned i) {
    return i < 2 ? noise(30) : (int16_t)(32767.0 * exp(-(double)(i - 2) / 92.0)) + noise(2);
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
static int16_t click(unsigned i) {
    return i % 4800 == 0 ? 32767 : i % 4800 == 1 ? -32768 : noise(30);
}

int main(void) {
    assert(!feed(48000, quiet));
    // Down after the confirmation window, held while flat.
    const unsigned held = feed(48000, press);
    assert(held >= 48000 - 2 - MIC_KEY_CONFIRM - 1 && held <= 48000 - 2 - MIC_KEY_CONFIRM + 1 &&
           k.down);
    // The release ends it at once; the bounce does not start a new press.
    assert(feed(400, release) <= 40 && !k.down);
    assert(!feed(48000, quiet));
    // A tone at full scale, a full-scale click every 100 ms: never the key.
    assert(!feed(480000, loud));
    assert(!feed(480000, click));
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
    puts("PASS in-line key: press, hold, release, no trigger from tones or clicks, stuck press "
         "dropped");
    return 0;
}
