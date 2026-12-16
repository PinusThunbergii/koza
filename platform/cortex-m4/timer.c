#include "timer.h"

// Both targets provide a fixed clock profile at build time.
#ifndef KOZA_SYSTICK_HZ
#define KOZA_SYSTICK_HZ 24000000u
#endif
_Static_assert(KOZA_SYSTICK_HZ >= 1000u && KOZA_SYSTICK_HZ % 1000u == 0u, "Invalid tick rate");
#ifndef KOZA_TICK_MS
#define KOZA_TICK_MS 1u
#endif
_Static_assert(KOZA_TICK_MS > 0 && KOZA_TICK_MS <= 0x1000000u / (KOZA_SYSTICK_HZ / 1000u),
               "Invalid reload");
static volatile uint32_t elapsed_ms;

void timer_start(void) {
    volatile uint32_t *const systick = (volatile uint32_t *)0xE000E010u;
    systick[0] = 0;
    elapsed_ms = 0;
    systick[1] = KOZA_SYSTICK_HZ / 1000u * KOZA_TICK_MS - 1u;
    systick[2] = 0;
    systick[0] = 7u; // Processor clock, exception enabled, counter enabled.
}

void systick_handler(void) {
    elapsed_ms += KOZA_TICK_MS;
}

uint32_t timer_ms(void) {
    return elapsed_ms;
}

void timer_wait(uint32_t last) {
    // A tick can arrive after the application checked time. Recheck while
    // exception entry is masked so a pending interrupt can wake WFI.
    __asm volatile("cpsid i" ::: "memory");
    if (elapsed_ms == last) {
        __asm volatile("dsb\n wfi" ::: "memory");
    }
    __asm volatile("cpsie i\n isb" ::: "memory");
}
