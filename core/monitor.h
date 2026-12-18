#ifndef KOZA_MONITOR_H
#define KOZA_MONITOR_H

#include "transparency.h"

// A common 48 kHz timeline, 48 frames per logical block. The board supplies
// monotonically numbered RX completions and the current TX block, modulo 2^32.
// The caller owns four writable staging slots, cleared or filled with fresh
// playback before reuse. Publish a slot to DMA only after a successful mix.
enum { MONITOR_SLOTS = 4 };
#ifdef KOZA_MONITOR_FAST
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
                                  const int16_t mic[PCM_BLOCK],
                                  struct stereo staging[MONITOR_SLOTS][PCM_BLOCK], bool enabled) {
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
    transparency_mix(&state->mixer, staging[target % MONITOR_SLOTS], mic, enabled);
    state->tracking = true;
    state->next = rx_completed + 1;
    return true;
}
#endif
