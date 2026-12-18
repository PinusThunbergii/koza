#ifndef KOZA_MONITOR_LIVE_H
#define KOZA_MONITOR_LIVE_H

#include "monitor_level.h"
#include "monitor_timing.h"
#ifdef KOZA_MONITOR_SMOOTH
#include "monitor_smooth.h"
#endif

// Finite 48 kHz bench trial. Feed only the isolated microphone contribution.
// Start with zero state and call once per completed DMA block. On failure
// discard the pending DMA slot and close the analog output. Never auto-rearm.
enum { LIVE_MS = 12000, LIVE_PEAK = LEVEL_PEAK / 2, LIVE_RMS = 2304, LIVE_FADE_MS = 20 };
enum { LIVE_BLOCKS = LIVE_MS * MONITOR_BLOCKS_PER_MS };
enum live_stop { LIVE_OK, LIVE_INPUT, LIVE_BOUND, LIVE_TONE, LIVE_LOUD, LIVE_END };
struct monitor_live {
#ifdef KOZA_MONITOR_SMOOTH
    struct monitor_smooth_level level;
#else
    struct monitor_level level;
#endif
#ifdef KOZA_MONITOR_HALF
    struct stereo window[PCM_BLOCK];
    unsigned first_energy;
#endif
    unsigned elapsed; // Completed DMA blocks
#ifdef KOZA_MONITOR_TONE_TRIAL
#ifndef KOZA_MONITOR_HALF
#error Tone comparison requires the isolated half-block profile
#endif
    unsigned original_ms;
#endif
#ifdef KOZA_MONITOR_TONE_NOISE
#ifndef KOZA_MONITOR_HALF
#error Noise comparison requires half blocks
#endif
    uint32_t tone_history;
#endif
    unsigned tonal_ms;
    unsigned loud_ms;
    enum live_stop stop;
};

static inline bool monitor_live_mute(struct monitor_live *s, struct stereo b[MONITOR_FRAMES],
                                     enum live_stop reason) {
    *s = (struct monitor_live){.stop = reason};
    for (unsigned i = 0; i < MONITOR_FRAMES; i++)
        b[i] = (struct stereo){0};
    return false;
}

// A single sinusoid satisfies x[n-1]+x[n+1] = 2*cos(w)*x[n].
// Fit the coefficient by least squares. This heuristic can also trip on
// external tones and cannot identify every form of acoustic feedback.
// Call only after both per-sample and block-energy bounds have passed.
static inline bool monitor_tone_fit(const struct stereo b[PCM_BLOCK], unsigned lag,
                                    unsigned divisor) {
    int32_t xx = 0, xy = 0, yy = 0;
    for (unsigned i = lag; i + lag < PCM_BLOCK; i++) {
        int x = b[i].left;
        int y = b[i - lag].left + b[i + lag].left;
        xx += x * x;
        xy += x * y;
        yy += y * y;
    }
    // Skip near-DC fits only at lag one. Later lags can span a full period.
    // The residual energy may be at most 1/divisor of the center energy.
    if (!xx || (lag == 1 && (int64_t)xy * 100 >= 198 * (int64_t)xx))
        return false;
    return (int64_t)xx * yy - (int64_t)xy * xy <= (int64_t)xx * xx / divisor;
}

static inline bool monitor_live_process(struct monitor_live *s, struct stereo b[MONITOR_FRAMES]) {
    if (s->stop)
        return monitor_live_mute(s, b, s->stop);
    if (s->elapsed >= LIVE_BLOCKS)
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
    for (unsigned i = 0; i < MONITOR_FRAMES; i++) {
#ifdef KOZA_MONITOR_SMOOTH
        int gain = (int)start + change * (int)(i + 1) / MONITOR_FRAMES;
        // 18 times the Q4 signal. Truncate only at the final PCM16 output.
        int y = b[i].left * gain * 9 / (8 * 256);
#else
        int gain = (int)(start + rise * (i + 1) / MONITOR_FRAMES);
        int y = (b[i].left * gain / 256) * 3 / 2 * 12;
#endif
        if (y > LIVE_PEAK || y < -LIVE_PEAK)
            return monitor_live_mute(s, b, LIVE_BOUND);
        unsigned edge = s->elapsed < LIVE_BLOCKS / 2
                            ? s->elapsed * MONITOR_FRAMES + i
                            : (LIVE_BLOCKS - s->elapsed) * MONITOR_FRAMES - 1 - i;
        if (edge < LIVE_FADE_MS * PCM_BLOCK)
            y = y * (int)edge / (LIVE_FADE_MS * PCM_BLOCK);
        b[i] = (struct stereo){(int16_t)y, (int16_t)y};
        energy += (unsigned)(y * y);
        if (energy > LIVE_RMS * LIVE_RMS * MONITOR_FRAMES)
            return monitor_live_mute(s, b, LIVE_BOUND);
    }
    // Each half must meet both limits independently. Keep the full
    // millisecond for tone and sustained-level detection without delaying TX.
    const struct stereo *window = b;
#ifdef KOZA_MONITOR_HALF
    unsigned half = s->elapsed % 2;
    for (unsigned i = 0; i < MONITOR_FRAMES; i++)
        s->window[half * MONITOR_FRAMES + i] = b[i];
    if (!half) {
        s->first_energy = energy;
        s->elapsed++;
        return true;
    }
    energy += s->first_energy;
    window = s->window;
#endif
    bool above_floor = energy >= 500u * 500 * PCM_BLOCK;
#ifdef KOZA_MONITOR_TONE_TRIAL
    // Closed-output reference on exactly the same input.
    bool original = above_floor && monitor_tone_fit(window, 1, 50);
    s->original_ms = original ? s->original_ms + 1 : 0;
#endif
#ifdef KOZA_MONITOR_TONE_NOISE
    // Require a fit at both spacings. Count 24 hits in the last 28 ms
    // so an occasional noisy window does not reset the full detector.
    bool tonal = above_floor && monitor_tone_fit(window, 1, 4) && monitor_tone_fit(window, 6, 4);
    s->tonal_ms -= (s->tone_history >> 27) & 1u;
    s->tone_history = (s->tone_history << 1) | (unsigned)tonal;
    s->tonal_ms += (unsigned)tonal;
#else
#ifdef KOZA_MONITOR_TONE_TRIAL
    bool tonal = original && monitor_tone_fit(window, 6, 50);
#else
    bool tonal = above_floor && monitor_tone_fit(window, 1, 50);
#endif
    s->tonal_ms = tonal ? s->tonal_ms + 1 : 0;
#endif
    s->loud_ms = energy >= 2000u * 2000 * PCM_BLOCK ? s->loud_ms + 1 : 0;
    if (s->tonal_ms >= 24)
        return monitor_live_mute(s, b, LIVE_TONE);
    if (s->loud_ms >= 50)
        return monitor_live_mute(s, b, LIVE_LOUD);
    s->elapsed++;
    return true;
}
#endif
