#ifndef KOZA_USB_HEADSET_H
#define KOZA_USB_HEADSET_H
#include "../engine.h"
#include <stdint.h>

// Read by the bench after the call returns. Locate it by its ELF symbol.
enum { HEADSET_MAGIC = 0x4b5a4853, HEADSET_DONE = 0x444f4e45 };
struct headset_report {
    uint32_t magic;
    uint32_t engine;  // first engine fault, 0 if none
    uint32_t analog;  // first analog fault, 0 if none
    uint32_t usb;     // 1: the USB stack did not start
    uint32_t ms;      // session length
    uint32_t loops;   // polling iterations
    uint32_t variant; // latency build: filter variant in use, 1-based
    struct engine_stats stats;
    uint32_t done; // written last
};
extern struct headset_report koza_report;
// USB string descriptor HEADSET_STRING, readable while the session runs:
// engine fault, analog fault, RX blocks, TX blocks, underruns, dropped
// frames, TX rate updates, mean playback queue depth, TX step, howl blocks,
// filter variant and loop count, in hex.
enum { HEADSET_STRING = 4 };
const uint16_t *headset_string(void);
#endif
