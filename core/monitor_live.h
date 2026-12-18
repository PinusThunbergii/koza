#ifndef KOZA_MONITOR_LIVE_H
#define KOZA_MONITOR_LIVE_H

#include "monitor_level.h"
#ifdef KOZA_MONITOR_SMOOTH
#include "monitor_smooth.h"
#endif

// Finite 48 kHz bench trial. Feed only the isolated microphone contribution.
// Start with zero state and call once per completed 1 ms block. On failure
// discard the pending DMA slot and close the analog output. Never auto-rearm.
enum { LIVE_MS = 12000, LIVE_PEAK = LEVEL_PEAK / 2, LIVE_RMS = 2304, LIVE_FADE_MS = 20 };
enum live_stop { LIVE_OK, LIVE_INPUT, LIVE_BOUND, LIVE_TONE, LIVE_LOUD, LIVE_END };
struct monitor_live {
#ifdef KOZA_MONITOR_SMOOTH
    struct monitor_smooth_level level;
#else
    struct monitor_level level;
#endif
    unsigned elapsed;
    unsigned tonal_ms;
    unsigned loud_ms;
    enum live_stop stop;
};

static inline bool monitor_live_mute(struct monitor_live *s, struct stereo b[PCM_BLOCK],
                                     enum live_stop reason) {
    *s = (struct monitor_live){.stop = reason};
    for (unsigned i = 0; i < PCM_BLOCK; i++)
        b[i] = (struct stereo){0};
    return false;
}

// A single sinusoid satisfies x[n-1]+x[n+1] = 2*cos(w)*x[n].
// Fit the coefficient by least squares. This heuristic can also trip on
// external tones and cannot identify every form of acoustic feedback.
// Call only after both per-sample and block-energy bounds have passed.
static inline bool monitor_live_tone(const struct stereo b[PCM_BLOCK]) {
    int32_t xx = 0, xy = 0, yy = 0;
    for (unsigned i = 1; i + 1 < PCM_BLOCK; i++) {
        int x = b[i].left;
        int y = b[i - 1].left + b[i + 1].left;
        xx += x * x;
        xy += x * y;
        yy += y * y;
    }
    // Skip near-DC fits. Allow residual energy up to 2% of center energy.
    if (!xx || (int64_t)xy * 100 >= 198 * (int64_t)xx)
        return false;
    return (int64_t)xx * yy - (int64_t)xy * xy <= (int64_t)xx * xx / 50;
}

static inline bool monitor_live_process(struct monitor_live *s, struct stereo b[PCM_BLOCK]) {
    if (s->stop)
        return monitor_live_mute(s, b, s->stop);
    if (s->elapsed >= LIVE_MS)
        return monitor_live_mute(s, b, LIVE_END);
    unsigned start;
#ifdef KOZA_MONITOR_SMOOTH
    if (!monitor_smooth_prepare(&s->level, b, &start))
        return monitor_live_mute(s, b, LIVE_INPUT);
    int change = (int)s->level.gain_q8 - (int)start;
#else
    if (!monitor_level_prepare(&s->level, b, &start))
        return monitor_live_mute(s, b, LIVE_INPUT);
    unsigned rise = s->level.gain_q8 - start;
#endif
    unsigned energy = 0;
    for (unsigned i = 0; i < PCM_BLOCK; i++) {
#ifdef KOZA_MONITOR_SMOOTH
        int gain = (int)start + change * (int)(i + 1) / PCM_BLOCK;
        // 18 times the Q4 signal. Truncate only at the final PCM16 output.
        int y = b[i].left * gain * 9 / (8 * 256);
#else
        int gain = (int)(start + rise * (i + 1) / PCM_BLOCK);
        int y = (b[i].left * gain / 256) * 3 / 2 * 12;
#endif
        if (y > LIVE_PEAK || y < -LIVE_PEAK)
            return monitor_live_mute(s, b, LIVE_BOUND);
        unsigned edge = s->elapsed < LIVE_MS / 2 ? s->elapsed * PCM_BLOCK + i
                                                 : (LIVE_MS - s->elapsed) * PCM_BLOCK - 1 - i;
        if (edge < LIVE_FADE_MS * PCM_BLOCK)
            y = y * (int)edge / (LIVE_FADE_MS * PCM_BLOCK);
        b[i] = (struct stereo){(int16_t)y, (int16_t)y};
        energy += (unsigned)(y * y);
        if (energy > LIVE_RMS * LIVE_RMS * PCM_BLOCK)
            return monitor_live_mute(s, b, LIVE_BOUND);
    }
    bool tonal = energy >= 500u * 500 * PCM_BLOCK && monitor_live_tone(b);
    s->tonal_ms = tonal ? s->tonal_ms + 1 : 0;
    s->loud_ms = energy >= 2000u * 2000 * PCM_BLOCK ? s->loud_ms + 1 : 0;
    if (s->tonal_ms >= 24)
        return monitor_live_mute(s, b, LIVE_TONE);
    if (s->loud_ms >= 50)
        return monitor_live_mute(s, b, LIVE_LOUD);
    s->elapsed++;
    return true;
}
#endif
