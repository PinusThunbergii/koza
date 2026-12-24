#ifndef KOZA_BES3005_IRQ_H
#define KOZA_BES3005_IRQ_H
// Critical sections against the USB interrupt (the only one Koza enables):
// the main loop brackets its side of the data the USB callbacks share.
#include <stdint.h>

static inline uint32_t irq_save(void) {
    uint32_t primask;
    __asm volatile("mrs %0, primask\ncpsid i" : "=r"(primask)::"memory");
    return primask;
}

static inline void irq_restore(uint32_t primask) {
    __asm volatile("msr primask, %0" ::"r"(primask) : "memory");
}
#endif
