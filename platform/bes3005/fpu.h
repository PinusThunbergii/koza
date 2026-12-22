#ifndef KOZA_BES3005_FPU_H
#define KOZA_BES3005_FPU_H
// The Cortex-M4F FPU (FPv4-SP, docs/hardware.md). Only the spectral
// suppression uses it (core/spectral_ns.c and core/rfft.c, built softfp).
#include <stdint.h>

#define FPU_CPACR (*(volatile uint32_t *)0xE000ED88u)

// CP10 and CP11 full access, before any FPU instruction. Returns CPACR as
// it was, for fpu_restore.
static inline uint32_t fpu_enable(void) {
    const uint32_t was = FPU_CPACR;
    FPU_CPACR = was | 0xFu << 20;
    __asm volatile("dsb\n isb" ::: "memory");
    return was;
}

// Hand the caller back the state it left: clear CONTROL.FPCA, set by the
// first FPU instruction (else the caller's exceptions stack the FPU frame
// too), then CPACR as it was.
static inline void fpu_restore(uint32_t cpacr) {
    uint32_t control;
    __asm volatile("mrs %0, control" : "=r"(control));
    __asm volatile("msr control, %0\n isb" ::"r"(control & ~4u) : "memory");
    FPU_CPACR = cpacr;
    __asm volatile("dsb\n isb" ::: "memory");
}

#endif
