#include "timer.h"

// Simulated frequency. Physical clock selection requires a board measurement.
enum { MODEL_HZ = 24000000 };
static volatile uint32_t elapsed_ms;

void timer_start(void) {
    volatile uint32_t *const systick = (volatile uint32_t *)0xE000E010u;
    systick[0] = 0;
    systick[1] = MODEL_HZ / 1000u - 1u;
    systick[2] = 0;
    systick[0] = 7u; // Processor clock, exception enabled, counter enabled.
}

void systick_handler(void) {
    ++elapsed_ms;
}

uint32_t timer_ms(void) {
    return elapsed_ms;
}
