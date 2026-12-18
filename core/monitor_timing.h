#ifndef KOZA_MONITOR_TIMING_H
#define KOZA_MONITOR_TIMING_H

#include "pcm.h"

// Keep USB packets and the protection window at 48 frames. Only the
// isolated monitor may split a millisecond over two DMA completions.
#ifdef KOZA_MONITOR_HALF
#ifndef KOZA_MONITOR_SMOOTH
#error Half-block monitoring requires the isolated 20-bit signal path
#endif
enum { MONITOR_BLOCKS_PER_MS = 2 };
#else
enum { MONITOR_BLOCKS_PER_MS = 1 };
#endif
enum { MONITOR_FRAMES = PCM_BLOCK / MONITOR_BLOCKS_PER_MS };
_Static_assert(48 == MONITOR_FRAMES * MONITOR_BLOCKS_PER_MS, "48 kHz timeline");

#endif
