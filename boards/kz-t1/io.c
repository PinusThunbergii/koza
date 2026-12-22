#include "io.h"
#include "../../platform/bes3005/regs.h"

// Shared GPIO registers. Physical pad selection belongs to the loader test.
enum { LED_MASK = 0x0Eu, KEY_MASK = 0x10u };
static volatile uint32_t *const gpio = (volatile uint32_t *)BES_GPIO;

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

uint8_t board_rgb_level(void) {
    return (uint8_t)((gpio[0x50 / 4] & LED_MASK) >> 1);
}
