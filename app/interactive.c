#include "button.h"
#include "io.h"
#include "pads.h"

uint32_t interactive(void);

// One returning call, no startup, writable static data, interrupt handlers or runtime.
__attribute__((section(".text.startup"))) uint32_t interactive(void) {
    const struct t1_ports ports = {(volatile uint32_t *)0x40001000u,
                                   (volatile uint32_t *)0x4000d000u};
    const volatile uint32_t *counter = (const volatile uint32_t *)0x40004004u;
    if (!t1_begin(ports))
        return 0xe0000001u;
    uint32_t color = 1, presses = 0, ms = 0, result = 0xe0000002u;
    board_rgb(color);
    const uint32_t start = *counter;
    struct button key = {0};
    for (uint32_t budget = 180000000u; budget > 0; --budget) {
        const uint32_t now = (start - *counter) / 16u;
        if (now == ms)
            continue;
        if (now != ms + 1u) {
            result = 0xe0000003u;
            break;
        }
        ms = now;
        if ((ports.gpio[0x50 / 4] & 14u) != (color << 1)) {
            result = 0xe0000004u;
            break;
        }
        if (ms == 15000u) {
            result = 0xa0000000u | (presses << 4) | color;
            break;
        }
        if (button_sample(&key, board_pressed(), ms)) {
            ++presses;
            color = color == 4u ? 1u : color << 1;
            board_rgb(color);
        }
    }
    return t1_restore(ports) ? result : 0xe0000005u;
}
