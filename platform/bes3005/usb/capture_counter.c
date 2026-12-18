// Synthetic mono source. Reserve zero for endpoint starvation.
#include "capture.h"

void capture_poll(void) {
    static uint16_t position;
    if (!capture_ready())
        return;
    int16_t block[48];
    for (unsigned i = 0; i < 48; i++)
        block[i] = (int16_t)(1 + ((position + i) & 0x3fff));
    if (capture_submit(block))
        position = (position + 48u) & 0x3fff;
}
