#ifndef KOZA_TX_RATE_H
#define KOZA_TX_RATE_H
#include <stdint.h>

// One second of stereo transfers, two per frame. Zero rejects the measurement.
// Keep the multiplier inside the range exercised by AUDIO-07.
static inline uint32_t tx_rate_q30(uint32_t words) {
    if (words < 91000u || words > 99000u)
        return 0;
    // Divide in two stages to avoid 64-bit division in a freestanding image.
    const uint32_t scaled = 96000u << 15;
    uint32_t high = scaled / words;
    uint32_t remainder = scaled % words;
    return (high << 15) + ((remainder << 15) + words / 2u) / words;
}

// Every 50 ms correct the accumulated word error relative to the original
// calibration. 223696 approximates 2^30 / 4800. Never compound corrections.
static inline uint32_t tx_track_q30(uint32_t initial, uint32_t actual, uint32_t target) {
    uint32_t error = actual > target ? actual - target : target - actual;
    if (error > 48 || initial < 0x3e000000u || initial > 0x44000000u)
        return 0;
    uint32_t offset = error * 223696u;
    uint32_t next = actual > target ? initial - offset : initial + offset;
    return next >= 0x3e000000u && next <= 0x44000000u ? next : 0;
}
#endif
