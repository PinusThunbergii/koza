#ifndef KOZA_MONITOR_GAIN_H
#define KOZA_MONITOR_GAIN_H
#include <stdint.h>

// One gain per window, at most 6x. Leave low-level background alone.
// Target RMS 128 before tapers with a peak ceiling of 384.
// Input is at most 12,000 samples with magnitudes below 1024.
// This keeps both sides of the squared RMS comparison within uint64_t.
static inline unsigned monitor_gain_q8(uint64_t energy, unsigned peak, unsigned frames) {
    if (!peak)
        return 256;
    unsigned hi = 384u * 256 / peak;
    if (hi > 1536)
        hi = 1536;
    if (energy < 8u * 8 * frames)
        return hi < 256 ? hi : 256;
    unsigned lo = 0;
    while (lo < hi) {
        unsigned mid = (lo + hi + 1) / 2;
        if (energy * mid * mid <= UINT64_C(128) * 128 * frames * 256 * 256)
            lo = mid;
        else
            hi = mid - 1;
    }
    return lo;
}

#endif
