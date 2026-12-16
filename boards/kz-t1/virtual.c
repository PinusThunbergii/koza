#include "io.h"

// Renode DesignWare fixture only. No pad or power configuration on real hardware.
enum { LED_MASK = 0x0Eu, KEY_MASK = 0x10u };
static volatile uint32_t *const gpio = (volatile uint32_t *)0x40001000u;

void board_rgb(uint32_t color) {
    const uint32_t bits = (color << 1) & LED_MASK;
    gpio[0] = (gpio[0] & ~(uint32_t)LED_MASK) | bits;
}

void board_init(void) {
    board_rgb(0);
    gpio[1] = (gpio[1] & ~(uint32_t)KEY_MASK) | LED_MASK;
}

bool board_pressed(void) {
    return (gpio[0x50 / 4] & KEY_MASK) == 0u;
}
