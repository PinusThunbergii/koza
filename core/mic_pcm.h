#ifndef KOZA_MIC_PCM_H
#define KOZA_MIC_PCM_H
#include <stdint.h>

// Microphone gain for the capture path. A codec RX word carries a signed
// 20-bit sample in its low bits (docs/codec-interface.md). PCM16 is
// sample * gain / 65536, saturated: gain 4096 keeps the top 16 bits, as the
// capture path did before it had a volume control.
enum {
    MIC_PCM_PLAIN = 4096,
    // The host's 0 dB: +20 dB over the plain top bits. The codec's ADC gain
    // is 409 (-20 dB of the stock table), so this is the stock firmware's
    // full microphone volume.
    MIC_PCM_TOP = 40960,
};

static inline int16_t mic_pcm(uint32_t word, uint32_t gain) {
    const int32_t sample = (int32_t)(word & 0x7ffffu) - (int32_t)(word & 0x80000u);
    const int64_t scaled = ((int64_t)sample * gain) >> 16;
    if (scaled > INT16_MAX)
        return INT16_MAX;
    if (scaled < INT16_MIN)
        return INT16_MIN;
    return (int16_t)scaled;
}

// Gain for a host volume as a linear q15 factor (32768 = 0 dB).
static inline uint32_t mic_pcm_gain(uint32_t q15) {
    if (q15 > 32768u)
        q15 = 32768u;
    return (q15 * 5u + 2u) / 4u;
}
#endif
