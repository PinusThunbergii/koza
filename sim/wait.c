#include "timer.h"

static volatile uint32_t stamps[3] __attribute__((section(".mailbox")));

int main(void) {
    timer_start();
    const uint32_t before = timer_ms();
    // Force the pending foreground decision to go stale before trying to sleep.
    while (timer_ms() == before) {
    }
    stamps[0] = timer_ms();
    timer_wait(before);
    stamps[1] = timer_ms();
    timer_wait(stamps[1]);
    stamps[2] = timer_ms();
    for (;;) {
        __asm volatile("wfi");
    }
}
