#ifndef KOZA_USB_CAPTURE_PCM_H
#define KOZA_USB_CAPTURE_PCM_H
#include <stdint.h>
#ifdef KOZA_USB_CAPTURE_HW_RATE
#ifdef KOZA_USB_CAPTURE_TRACK
#error Select only one RX rate controller
#endif
#include <stdbool.h>
// The board starts RX at nominal before DMA and restores it after DMA stops.
// A failed update must latch a board fault and stop publishing samples.
bool capture_set_step(uint32_t step_q30);
#endif

// Contiguous slots of CAPTURE_MS each, 160 ms in all. The board supplies a
// monotonic active block index. UINT32_MAX signals a stopped or invalid
// chain. Only completed blocks are read. The reader starts once
// CAPTURE_TARGET packets are complete and the rate control keeps that many
// unread: two blocks, but at least 20 ms, because the proportional control
// settles below its target by about 13 packets at a 2 % rate error. The
// recording latency is about CAPTURE_TARGET plus half a block.
#ifndef KOZA_CAPTURE_MS
#define KOZA_CAPTURE_MS 5
#endif
enum {
    CAPTURE_MS = KOZA_CAPTURE_MS,
    CAPTURE_PACKET = 48,
    CAPTURE_WORDS = CAPTURE_PACKET * CAPTURE_MS,
    CAPTURE_SLOTS = 160 / CAPTURE_MS,
    CAPTURE_TARGET = 2 * CAPTURE_MS > 20 ? 2 * CAPTURE_MS : 20, // packets
};
_Static_assert(160 % CAPTURE_MS == 0 && CAPTURE_SLOTS >= 4, "capture slots");
uint32_t capture_active_block(void);
// Words the DMA has written so far into the active block (0 if unknown).
uint32_t capture_written(void);
const volatile uint32_t *capture_slot(unsigned slot);
// The same slot for writing back a processed block that the DMA has
// finished with (spectral suppression).
volatile uint32_t *capture_slot_rewrite(unsigned slot);
#endif
