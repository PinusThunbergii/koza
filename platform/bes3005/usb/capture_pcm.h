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

// Four contiguous slots. The board supplies a monotonic active block index.
// UINT32_MAX signals a stopped or invalid chain. Only completed blocks are read.
enum { CAPTURE_SLOTS = 4, CAPTURE_WORDS = 1920, CAPTURE_PACKET = 48 };
uint32_t capture_active_block(void);
const volatile uint32_t *capture_slot(unsigned slot);
#endif
