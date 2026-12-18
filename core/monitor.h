#ifndef KOZA_MONITOR_H
#define KOZA_MONITOR_H

#include "transparency.h"
#include "monitor_timing.h"

#ifdef KOZA_MONITOR_SMOOTH
#include "monitor_smooth.h"
typedef int32_t monitor_sample;
#else
typedef int16_t monitor_sample;
#endif

// A common 48 kHz timeline, MONITOR_FRAMES per logical block. The board supplies
// monotonically numbered RX completions and the current TX block, modulo 2^32.
// The caller owns four writable staging slots, cleared or filled with fresh
// playback before reuse. Publish a slot to DMA only after a successful mix.
enum { MONITOR_SLOTS = 4 };
#if defined(KOZA_MONITOR_FAST) || defined(KOZA_MONITOR_SMOOTH)
enum { MONITOR_DELAY_BLOCKS = 2 };
#else
enum { MONITOR_DELAY_BLOCKS = 3 };
#endif
struct monitor {
    struct transparency mixer;
    uint32_t next;
    bool tracking;
    bool fault;
};

static inline bool monitor_render(struct monitor *state, uint32_t rx_completed, uint32_t tx_active,
                                  const monitor_sample mic[MONITOR_FRAMES],
                                  struct stereo staging[MONITOR_SLOTS][MONITOR_FRAMES],
                                  bool enabled) {
    uint32_t target = rx_completed + MONITOR_DELAY_BLOCKS;
    uint32_t ahead = target - tx_active;
    // Never overwrite the active slot or accumulate delayed microphone audio.
    // On a missed deadline the board must drop pending monitor contributions
    // and resynchronize both cursors before resetting the state to zero.
    if (state->fault || !mic || ahead < 1 || ahead >= MONITOR_DELAY_BLOCKS ||
        (state->tracking && rx_completed != state->next)) {
        *state = (struct monitor){.fault = true};
        return false;
    }
#ifdef KOZA_MONITOR_SMOOTH
    // Isolated Q4 microphone samples must pass through monitor_live_process before TX.
    if (!monitor_smooth_filter(&state->mixer, staging[target % MONITOR_SLOTS], mic, enabled)) {
        *state = (struct monitor){.fault = true};
        return false;
    }
#else
    transparency_mix(&state->mixer, staging[target % MONITOR_SLOTS], mic, enabled);
#endif
    state->tracking = true;
    state->next = rx_completed + 1;
    return true;
}
#endif
