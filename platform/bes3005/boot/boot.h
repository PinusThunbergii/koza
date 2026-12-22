#ifndef KOZA_BOOT_H
#define KOZA_BOOT_H
// Boot mode, watchdog and chip reset, as confirmed on T1
// (docs/codec-interface.md section 10). Shared by the flash switch and the
// standalone headset image.
#include "../regs.h"
#include <stdint.h>

enum {
    // Set by the switch before it starts Koza; Koza clears it once healthy.
    // Survives a watchdog reset and is left alone by the ROM, the update
    // loader and the stock firmware.
    BOOT_ATTEMPT = 1u << 31,
    // About 4 s to the reset at 16 kHz: two periods of LOAD.
    WATCHDOG_LOAD = 32000u,
};
// SP805 words and the key that unlocks writes to them.
#define WDT_LOAD (BES_WDT + 0x000u)
#define WDT_CONTROL (BES_WDT + 0x008u) // bit 0 interrupt, bit 1 reset
#define WDT_INTCLR (BES_WDT + 0x00cu)
#define WDT_LOCK (BES_WDT + 0xc00u)
#define WDT_UNLOCK 0x1acce551u

// The boot mode register stores a write two bits higher than it reads.
static inline uint32_t boot_mode(void) {
    return BES_REG(BES_CMU_BOOT_MODE);
}
static inline void boot_mode_change(uint32_t set, uint32_t clear) {
    BES_REG(BES_CMU_BOOT_MODE) = ((boot_mode() | set) & ~clear & 0xfffffff0u) >> 2;
}

// SP805: unlock, load, interrupt then reset on the second timeout.
static inline void watchdog_start(void) {
    BES_REG(WDT_LOCK) = WDT_UNLOCK;
    BES_REG(WDT_LOAD) = WATCHDOG_LOAD;
    BES_REG(WDT_CONTROL) = 3u;
}
// Any write to INTCLR reloads the counter.
static inline void watchdog_feed(void) {
    BES_REG(WDT_LOCK) = WDT_UNLOCK;
    BES_REG(WDT_INTCLR) = 1u;
}

// Whatever started us may have left interrupts enabled, with its own
// handlers: the download loader runs its USB this way. Koza polls and enables
// nothing, and must not share the hardware with those handlers.
static inline void interrupts_off(void) {
    __asm volatile("cpsid i");
    for (unsigned i = 0; i < 8; i++) {
        BES_REG(ARM_NVIC_ICER + 4 * i) = 0xffffffffu;
        BES_REG(ARM_NVIC_ICPR + 4 * i) = 0xffffffffu;
    }
    BES_REG(ARM_SYST_CSR) = 0;
    __asm volatile("dsb\nisb\ncpsie i");
}

// Global reset: CMU PRESET_SET bit 15.
__attribute__((noreturn)) static inline void chip_reset(void) {
    BES_REG(BES_CMU_RESET_SET) = 1u << 15;
    for (;;) {
    }
}
#endif
