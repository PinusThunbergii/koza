#ifndef KOZA_BES3005_FPU_H
#define KOZA_BES3005_FPU_H
// The Cortex-M4F FPU (FPv4-SP, docs/hardware.md). The spectral suppression
// uses it in the main loop and the equalizer in the USB interrupt (both
// built softfp), so an interrupt must save the main loop's FPU registers.
#include <stdint.h>

#define FPU_CPACR (*(volatile uint32_t *)0xE000ED88u)
#define FPU_FPCCR (*(volatile uint32_t *)0xE000EF34u)
enum { FPU_ASPEN = 1u << 31, FPU_LSPEN = 1u << 30 };

struct fpu_state {
    uint32_t cpacr, fpccr;
};

// CP10 and CP11 full access, before any FPU instruction, and automatic
// (lazy) saving of the FPU registers on exception entry: the caller may have
// it off, and then the equalizer in the interrupt overwrote the suppression's
// registers. Returns the state as it was, for fpu_restore.
static inline struct fpu_state fpu_enable(void) {
    const struct fpu_state was = {FPU_CPACR, FPU_FPCCR};
    FPU_FPCCR = was.fpccr | FPU_ASPEN | FPU_LSPEN;
    FPU_CPACR = was.cpacr | 0xFu << 20;
    __asm volatile("dsb\n isb" ::: "memory");
    return was;
}

// Hand the caller back the state it left: clear CONTROL.FPCA, set by the
// first FPU instruction (else the caller's exceptions stack the FPU frame
// too), then FPCCR and CPACR as they were. Interrupts are off by then.
static inline void fpu_restore(struct fpu_state was) {
    uint32_t control;
    __asm volatile("mrs %0, control" : "=r"(control));
    __asm volatile("msr control, %0\n isb" ::"r"(control & ~4u) : "memory");
    FPU_FPCCR = was.fpccr;
    FPU_CPACR = was.cpacr;
    __asm volatile("dsb\n isb" ::: "memory");
}

#endif
