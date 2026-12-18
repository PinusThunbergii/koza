#ifndef KOZA_MONITOR_GAIN_H
#define KOZA_MONITOR_GAIN_H
#include <stdint.h>

// One gain per window. Leave low-level background alone.
// PCM16 windows have at most 12,000 magnitudes below 1024. The Q4
// monitor uses at most 48 magnitudes below 16384 with gain at most 12.
// Both squared RMS comparisons fit in uint64_t.
static inline unsigned monitor_gain_bound_q8(uint64_t energy, unsigned peak, unsigned frames,
                                             unsigned min_rms, unsigned max_q8, unsigned rms) {
    if (!peak)
        return min_rms ? 256 : max_q8;
    unsigned hi = 3 * rms * 256 / peak;
    if (hi > max_q8)
        hi = max_q8;
    if (energy < min_rms * min_rms * frames)
        return hi < 256 ? hi : 256;
    unsigned lo = 0;
    while (lo < hi) {
        unsigned mid = (lo + hi + 1) / 2;
        if (energy * mid * mid <= (uint64_t)rms * rms * frames * 256 * 256)
            lo = mid;
        else
            hi = mid - 1;
    }
    return lo;
}

static inline unsigned monitor_gain_limited_q8(uint64_t energy, unsigned peak, unsigned frames,
                                               unsigned min_rms, unsigned max_q8) {
    return monitor_gain_bound_q8(energy, peak, frames, min_rms, max_q8, 128);
}

// Keep the delayed echo independent of the live monitor profile.
static inline unsigned monitor_gain_q8(uint64_t energy, unsigned peak, unsigned frames) {
    return monitor_gain_limited_q8(energy, peak, frames, 8, 6 * 256);
}

#endif
