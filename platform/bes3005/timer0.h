#ifndef KOZA_TIMER0_H
#define KOZA_TIMER0_H
#include <stdint.h>

// Free-running downcounter sampled in the resident loader (GPIO-06).
static inline uint32_t timer0_sample(void) {
    return *(const volatile uint32_t *)0x40004004u;
}
#endif
