#ifndef KOZA_CAPTURE_RATE_H
#define KOZA_CAPTURE_RATE_H
#include "capture_pcm.h"
#include <stdbool.h>
#include <stddef.h>

// Q15 source position within one DMA block. One owner in the USB polling loop.
enum { CAPTURE_ONE = 32768, CAPTURE_LIMIT = CAPTURE_WORDS * CAPTURE_ONE };
struct capture_rate {
    uint32_t phase, boundary, step;
};

// The T1 fixture produced about 46.85 kHz. Start at 125/128 of the USB rate.
// Compare backlog only at a completed DMA boundary to remove the 40 ms sawtooth.
static inline void capture_adjust(struct capture_rate *rate, uint32_t active, uint32_t block) {
    if (rate->boundary == active)
        return;
    rate->boundary = active;
    int32_t backlog =
        (int32_t)((active - block) * CAPTURE_WORDS) - (int32_t)(rate->phase / CAPTURE_ONE);
    int32_t correction = backlog - 2 * CAPTURE_WORDS;
    if (correction < -850)
        correction = -850;
    if (correction > 1400)
        correction = 1400;
    rate->step = (uint32_t)(32000 + correction);
}

static inline int32_t capture_signed(uint32_t word) {
    return (int32_t)((word & 0xfffffu) ^ 0x80000u) - 524288;
}

// Only read the second slot if it has completed. Keep 10 fractional bits in
// the mix so even the largest signed input fits in 32 bits.
static inline bool capture_interpolate(const struct capture_rate *rate, uint32_t active,
                                       uint32_t block, int16_t pcm[CAPTURE_PACKET]) {
    uint32_t end = rate->phase + rate->step * (CAPTURE_PACKET - 1);
    bool cross = (end / CAPTURE_ONE + 1) >= CAPTURE_WORDS;
    if (cross && active - block < 2)
        return false;
    const volatile uint32_t *slot = capture_slot(block % CAPTURE_SLOTS);
    const volatile uint32_t *next = cross ? capture_slot((block + 1) % CAPTURE_SLOTS) : NULL;
    for (unsigned i = 0; i < CAPTURE_PACKET; i++) {
        uint32_t phase = rate->phase + rate->step * i;
        unsigned j = phase / CAPTURE_ONE;
        int32_t frac = (int32_t)((phase % CAPTURE_ONE) >> 5);
        int32_t a = capture_signed(j < CAPTURE_WORDS ? slot[j] : next[j - CAPTURE_WORDS]);
        ++j;
        int32_t b = capture_signed(j < CAPTURE_WORDS ? slot[j] : next[j - CAPTURE_WORDS]);
        int32_t mix = a * (1024 - frac) + b * frac;
        // Floor division by 16384, including negative inputs, without signed shifts.
        pcm[i] = (int16_t)((mix + 536870912) / 16384 - 32768);
    }
    return true;
}
#endif
