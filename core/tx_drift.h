#ifndef KOZA_TX_DRIFT_H
#define KOZA_TX_DRIFT_H
#include <stdbool.h>
#include <stdint.h>

// Playback clock drift, corrected the way the stock T1 firmware does it
// (docs/firmware.md, "Playback clock drift"): measure how far the queue depth
// has moved since a baseline, and only when it has moved by a threshold, set
// the step once from the measured clock ratio plus a small pull towards the
// target depth. Then start a new baseline. Between corrections the step stays
// fixed, so the output sees few, small changes.
//
// The pull is not added up: each correction sets the step to the clock
// estimate plus the pull for the distance now. A queue far from the target
// (after a start or a host stall) is brought back within about two seconds.
//
// Units: depths in frames at the playback rate, time in ticks of a
// free-running up-counter at TX_DRIFT_TICK_HZ, the step in the codec's Q30.
enum {
    TX_DRIFT_TICK_HZ = 16000,
    // Correct when the depth has moved this many 48 kHz frames (stock: 10).
    TX_DRIFT_THRESHOLD_48K = 10,
    // The pull towards the target: at most this many ppm (stock: 20), reached
    // at this distance in 48 kHz frames.
    TX_DRIFT_PULL_PPM = 20,
    TX_DRIFT_PULL_FRAMES_48K = 48,
    // A correction waits for this much time since the baseline, so the
    // frequency estimate rests on at least this many frames. A large clock
    // error crosses the threshold sooner and still gets a fair estimate.
    TX_DRIFT_MIN_MS = 150,
    // Far from the target, correct at least this often, and aim to be back
    // within TX_DRIFT_RECOVER_MS.
    TX_DRIFT_FAR_MS = 500,
    // A baseline older than this starts over (the clocks then agree within
    // a few ppm; the pull still keeps the depth).
    TX_DRIFT_MAX_MS = 600000,
    TX_DRIFT_RECOVER_MS = 2000,
};

struct tx_drift {
    uint32_t hz, threshold, pull_frames;
    int32_t target;
    int32_t base_depth;
    uint32_t base_tick;
    // The step that matches the host clock, as last measured; 0 before.
    uint32_t ratio;
    bool measuring;
    uint32_t corrections;
};

// Start over at a playback rate and target depth. The next update sets the
// baseline. At high rates the target is short (1.3 ms at 384 kHz), so the
// threshold and the pull distance are kept to a fraction of it.
void tx_drift_reset(struct tx_drift *s, uint32_t hz, uint32_t target_depth);

// One measurement window: the mean depth over it and the time now (the
// counter ticks up). Returns the step to use; when it differs from step, a new
// baseline starts with the next update.
uint32_t tx_drift_update(struct tx_drift *s, uint32_t step, int32_t mean_depth, uint32_t now_tick);
#endif
