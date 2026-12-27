#include "tx_drift.h"

static int32_t magnitude(int32_t v) {
    return v < 0 ? -v : v;
}

static uint32_t at_most(uint32_t v, uint32_t limit) {
    return v < limit ? v : limit;
}

void tx_drift_reset(struct tx_drift *s, uint32_t hz, uint32_t target_depth) {
    s->hz = hz ? hz : 48000u;
    s->target = (int32_t)target_depth;
    s->threshold = at_most(TX_DRIFT_THRESHOLD_48K * s->hz / 48000u, target_depth / 8u);
    if (s->threshold < 2u)
        s->threshold = 2u;
    s->pull_frames = at_most(TX_DRIFT_PULL_FRAMES_48K * s->hz / 48000u, target_depth / 2u);
    if (s->pull_frames < 1u)
        s->pull_frames = 1u;
    s->base_depth = 0;
    s->base_tick = 0;
    s->ratio = 0;
    s->measuring = false;
    s->corrections = 0;
}

uint32_t tx_drift_update(struct tx_drift *s, uint32_t step, int32_t mean_depth, uint32_t now_tick) {
    if (!s->measuring) {
        s->base_depth = mean_depth;
        s->base_tick = now_tick;
        s->measuring = true;
        return step;
    }
    const int32_t drift = mean_depth - s->base_depth, distance = mean_depth - s->target;
    const bool drifted = magnitude(drift) >= (int32_t)s->threshold,
               far = magnitude(distance) >= (int32_t)s->pull_frames;
    const uint32_t ticks = now_tick - s->base_tick, tick_ms = TX_DRIFT_TICK_HZ / 1000u;
    if (ticks < TX_DRIFT_MIN_MS * tick_ms)
        return step;
    if (!drifted && !(far && ticks >= TX_DRIFT_FAR_MS * tick_ms)) {
        // A clock this close needs no correction; keep the products below in 32 bits.
        if (ticks / tick_ms > TX_DRIFT_MAX_MS)
            s->measuring = false;
        return step;
    }
    // 32-bit arithmetic only: 64-bit division would cost the image about a
    // kilobyte of library code. Every rate is a multiple of 100 Hz.
    const uint32_t frames = ticks / tick_ms * (s->hz / 100u) / 10u;
    // A growing queue means the host sends faster than the DAC takes: the
    // matching step is larger, by step * drift / frames (to within |drift| of
    // the last unit). Below the threshold the drift is mostly measurement
    // noise, so the last estimate stands.
    if (drifted && frames)
        s->ratio = (uint32_t)((int32_t)step + drift * (int32_t)(step / frames));
    else if (!s->ratio)
        s->ratio = step;
    // The pull, in step units: TX_DRIFT_PULL_PPM at pull_frames, proportional
    // inside; past it, enough to be back within TX_DRIFT_RECOVER_MS.
    int32_t pull =
        (int32_t)(s->ratio / 1000000u) * TX_DRIFT_PULL_PPM * distance / (int32_t)s->pull_frames;
    if (far) {
        const int32_t back = (int32_t)(s->ratio / (s->hz / 1000u * TX_DRIFT_RECOVER_MS)) * distance;
        if (magnitude(back) > magnitude(pull))
            pull = back;
    }
    s->measuring = false;
    const uint32_t next = (uint32_t)((int32_t)s->ratio + pull);
    if (next != step)
        s->corrections++;
    return next;
}
