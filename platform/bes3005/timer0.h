#ifndef KOZA_TIMER0_H
#define KOZA_TIMER0_H
#include "regs.h"
#include <stdint.h>

// Free-running downcounter sampled in the resident loader (GPIO-06).
static inline uint32_t timer0_sample(void) {
    return BES_REG(BES_TIMER0 + 0x04u);
}
#endif
