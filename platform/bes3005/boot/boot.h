#ifndef KOZA_BOOT_H
#define KOZA_BOOT_H
// Boot mode, watchdog and chip reset, as confirmed on T1
// (docs/codec-interface.md section 10). Shared by the flash switch and the
// standalone headset image.
#include <stdint.h>

enum {
    // Set by the switch before it starts Koza; Koza clears it once healthy.
    // Survives a watchdog reset and is left alone by the ROM, the update
    // loader and the stock firmware.
    BOOT_ATTEMPT = 1u << 31,
    // About 4 s to the reset at 16 kHz: two periods of LOAD.
    WATCHDOG_LOAD = 32000u,
};
#define BOOT_REG(a) (*(volatile uint32_t *)(a))

// The boot mode register stores a write two bits higher than it reads.
static inline uint32_t boot_mode(void) {
    return BOOT_REG(0x40000050u);
}
static inline void boot_mode_change(uint32_t set, uint32_t clear) {
    BOOT_REG(0x40000050u) = ((boot_mode() | set) & ~clear & 0xfffffff0u) >> 2;
}

// SP805: unlock, load, interrupt then reset on the second timeout.
static inline void watchdog_start(void) {
    BOOT_REG(0x40002c00u) = 0x1acce551u;
    BOOT_REG(0x40002000u) = WATCHDOG_LOAD;
    BOOT_REG(0x40002008u) = 3u;
}
// Any write to INTCLR reloads the counter.
static inline void watchdog_feed(void) {
    BOOT_REG(0x40002c00u) = 0x1acce551u;
    BOOT_REG(0x4000200cu) = 1u;
}

// Global reset: CMU PRESET_SET bit 15.
__attribute__((noreturn)) static inline void chip_reset(void) {
    BOOT_REG(0x4000003cu) = 1u << 15;
    for (;;) {
    }
}
#endif
