// Host test of the stock-style playback drift correction (core/tx_drift.c):
// a host clock off by some ppm against the DAC, the queue depth seen every
// 50 ms with measurement noise. The step must converge with few corrections,
// and the queue must stay well away from empty and full.
#include "../core/tx_drift.h"
#include "check.h"

#include <stdint.h>
#include <stdio.h>

enum { WINDOW_TICKS = 800, TARGET = 192 };

static uint32_t rng = 12345;
static int noise(int span) {
    rng = rng * 1103515245u + 12345u;
    return (int)((rng >> 16) % (2u * (unsigned)span + 1u)) - span;
}

struct run {
    unsigned corrections, last_correction_s;
    double worst_distance, final_ppm;
};

static struct run simulate(uint32_t hz, double host_ppm, int start_offset, unsigned seconds) {
    const uint32_t nominal = 0x418937u << 8; // any Q30 step near the 48 kHz one
    const double exact = nominal * (1.0 + host_ppm * 1e-6);
    // The engine's target: 4 ms at 48 kHz, at most 512 frames.
    const uint32_t scaled = TARGET * (hz / 1000u) / 48u;
    const int32_t target = (int32_t)(scaled > 512u ? 512u : scaled);
    struct tx_drift s;
    tx_drift_reset(&s, hz, (uint32_t)target);
    uint32_t step = nominal, tick = 7u;
    double depth = target + start_offset * (double)hz / 48000.0;
    struct run r = {0, 0, 0, 0};
    const unsigned windows = seconds * 20u;
    for (unsigned w = 0; w < windows; w++) {
        // In 50 ms the host sends hz/20 frames; the DAC takes hz/20 * step/exact.
        depth += hz / 20.0 * (1.0 - step / exact);
        tick += WINDOW_TICKS;
        const uint32_t next = tx_drift_update(&s, step, (int32_t)(depth + 0.5) + noise(3), tick);
        if (next != step) {
            r.corrections++;
            r.last_correction_s = w / 20u;
        }
        step = next;
        const double distance = depth - target < 0 ? target - depth : depth - target;
        if (w > 20u * 5u && distance > r.worst_distance)
            r.worst_distance = distance;
    }
    r.final_ppm = (step / exact - 1.0) * 1e6;
    return r;
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    static const double offsets[] = {0.0, 30.0, -80.0, 250.0, -500.0};
    for (unsigned i = 0; i < sizeof offsets / sizeof offsets[0]; i++) {
        const struct run r = simulate(48000, offsets[i], 0, 300);
        printf(
            "48 kHz %+5.0f ppm: %u corrections, last at %u s, final %+.1f ppm, worst %.0f frames\n",
            offsets[i], r.corrections, r.last_correction_s, r.final_ppm, r.worst_distance);
        // Between corrections up to the threshold over the last interval remains.
        CHECK(r.final_ppm < 15.0 && r.final_ppm > -15.0);
        // The old controller wrote the step about six times a second.
        CHECK(r.corrections <= 40u);
        CHECK(r.worst_distance < 150.0);
    }
    // A large clock error (the simulator's 1.5 percent) settles in a few
    // corrections and leaves the queue clear of empty.
    const struct run big = simulate(48000, -15000.0, 0, 30);
    printf("48 kHz -15000 ppm: %u corrections, final %+.1f ppm, worst after 5 s %.0f\n",
           big.corrections, big.final_ppm, big.worst_distance);
    CHECK(big.final_ppm < 15.0 && big.final_ppm > -15.0 && big.worst_distance < 100.0);
    // A queue that starts far from the target comes back.
    const struct run far = simulate(48000, 100.0, 120, 300);
    printf("48 kHz start +120 frames: %u corrections, final %+.1f ppm, worst after 5 s %.0f\n",
           far.corrections, far.final_ppm, far.worst_distance);
    CHECK(far.worst_distance < 170.0);
    // Higher rates scale the thresholds with the rate.
    const struct run hi = simulate(384000, -120.0, 0, 120);
    printf("384 kHz -120 ppm: %u corrections, final %+.1f ppm, worst %.0f frames\n", hi.corrections,
           hi.final_ppm, hi.worst_distance);
    CHECK(hi.final_ppm < 15.0 && hi.final_ppm > -15.0);
    // The 384 kHz queue is 512 frames deep.
    CHECK(hi.worst_distance < 256.0);
    puts("PASS tx_drift");
    return 0;
}
