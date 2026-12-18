#ifndef KOZA_TX_RATE_H
#define KOZA_TX_RATE_H
#include <stdint.h>

// One second of stereo transfers, two per frame. Zero rejects the measurement.
#ifdef KOZA_TX_44100
enum { TX_HZ = 44100, TX_MIN = 0x38800000, TX_MAX = 0x3f000000 };
#else
enum { TX_HZ = 48000, TX_MIN = 0x3e000000, TX_MAX = 0x44000000 };
#endif
enum { TX_INTERVAL_WORDS = TX_HZ / 10, TX_DELTA = (1u << 30) / TX_INTERVAL_WORDS };

static inline uint32_t tx_rate_q30(uint32_t words) {
    if (words < 91000u || words > 99000u)
        return 0;
    // Divide in two stages to avoid 64-bit division in a freestanding image.
    const uint32_t scaled = (2u * TX_HZ) << 15;
    uint32_t high = scaled / words;
    uint32_t remainder = scaled % words;
    return (high << 15) + ((remainder << 15) + words / 2u) / words;
}

// Every 50 ms correct the accumulated word error relative to the original
// calibration. The step is Q30 per stereo word. Never compound corrections.
static inline uint32_t tx_track_q30(uint32_t initial, uint32_t actual, uint32_t target) {
    uint32_t error = actual > target ? actual - target : target - actual;
    if (error > 48 || initial < TX_MIN || initial > TX_MAX)
        return 0;
    uint32_t offset = error * TX_DELTA;
    uint32_t next = actual > target ? initial - offset : initial + offset;
    return next >= TX_MIN && next <= TX_MAX ? next : 0;
}

// Stereo OUT. Sample the lead every 1920 frames at either USB rate.
// Drain an excess over roughly 400 ms, relative to the initial DMA position.
// Zero signals an invalid position. Never feed it to the codec.
enum { TX_LEAD_MIN = 2112, TX_LEAD_MAX = 5568, TX_LEAD_TRIM = 576 };
static inline uint32_t tx_lead_q30(uint32_t initial_frames, uint32_t lead_frames) {
    if (initial_frames < 2880 || initial_frames > 4800 || lead_frames < TX_LEAD_MIN ||
        lead_frames > TX_LEAD_MAX)
        return 0;
    int32_t error = (int32_t)lead_frames - (int32_t)initial_frames;
    if (error > TX_LEAD_TRIM)
        error = TX_LEAD_TRIM;
    if (error < -TX_LEAD_TRIM)
        error = -TX_LEAD_TRIM;
    int32_t correction = error * ((1 << 30) / (TX_HZ * 2 / 5));
    return (uint32_t)((int32_t)tx_rate_q30(93750) + correction);
}
#endif
