// The flash switch: the firmware the update loader starts from slot B. It
// decides between the Koza image in free flash and the stock firmware in
// slot A, so that the stock firmware, and with it the download loader, stays
// reachable whatever Koza does. Facts: docs/codec-interface.md section 10;
// design: docs/standalone-boot.md.
#include "flash_image.h"
#include <stdint.h>

#ifndef SWITCH_STOCK_ENTRY
// Slot A's entry through the execute alias: image start + the 32-byte header,
// the SDK convention. To be confirmed before this image goes to flash.
#define SWITCH_STOCK_ENTRY 0x0c006021u
#endif
enum {
    FLASH_DATA = 0x3c000000u,
    KOZA_OFFSET = 0x51000u,
    // Boot mode register: written two bits lower than it reads (T1).
    ATTEMPT = 1u << 31,
    // About 4 s to the reset at 16 kHz, two periods of LOAD.
    WATCHDOG_LOAD = 32000u,
};
#define REG(a) (*(volatile uint32_t *)(a))
#define BOOTMODE REG(0x40000050u)
#define PAD_MUX REG(0x4000d004u)
#define PAD_DOMAIN REG(0x4000d008u)
#define PAD_UP REG(0x4000d02cu)
#define GPIO_IN REG(0x40001050u)

struct boot_struct {
    uint32_t magic;
    uint16_t security, version;
    uint32_t reserved, build_info;
    uint32_t more[4];
};
// The update loader checks only the magic (T1).
__attribute__((section(".boot_struct"), used)) static const struct boot_struct header = {
    .magic = 0xbe57ec1cu};

static void bootmode(uint32_t set, uint32_t clear) {
    BOOTMODE = ((BOOTMODE | set) & ~clear & 0xfffffff0u) >> 2;
}

static void spin(uint32_t loops) {
    for (volatile uint32_t i = 0; i < loops; i++) {
    }
}

static bool key_held(void) {
    // GPIO4 as a GPIO with its pull-up, as Koza sets it, then put back what
    // the loader left, so the stock firmware starts in the state it expects.
    const uint32_t mux = PAD_MUX, domain = PAD_DOMAIN, up = PAD_UP;
    PAD_MUX = mux & ~0xf0000u;
    PAD_DOMAIN = 0x31u;
    PAD_UP = up | 0x10u;
    spin(20000);
    unsigned low = 0;
    for (unsigned i = 0; i < 16; i++) {
        low += !(GPIO_IN & 0x10u);
        spin(2000);
    }
    PAD_UP = up;
    PAD_DOMAIN = domain;
    PAD_MUX = mux;
    return low == 16;
}

__attribute__((noreturn)) static void jump(uint32_t entry, uint32_t stack) {
    if (stack)
        __asm volatile("msr msp, %0" ::"r"(stack));
    ((void (*)(void))entry)();
    for (;;) {
    }
}

__attribute__((noreturn)) void koza_switch(void);
__attribute__((section(".switch_entry"), noreturn, used)) void koza_switch(void) {
    const bool attempt = BOOTMODE & ATTEMPT;
    const bool key = key_held();
    const struct koza_image_header *h =
        (const struct koza_image_header *)(FLASH_DATA + KOZA_OFFSET);
    const uint8_t *payload = (const uint8_t *)(h + 1);
    if (switch_decide(key, attempt, koza_image_valid(h, payload)) == SWITCH_KOZA) {
        // Koza clears ATTEMPT once it is healthy; a hang before that ends in
        // the watchdog reset, and the next start goes to stock.
        bootmode(ATTEMPT, 0);
        uint32_t *to = (uint32_t *)h->load;
        const uint32_t *from = (const uint32_t *)payload;
        for (uint32_t i = 0; i < h->length / 4; i++)
            to[i] = from[i];
        REG(0x40002c00u) = 0x1acce551u;
        REG(0x40002000u) = WATCHDOG_LOAD;
        REG(0x40002008u) = 3u;
        jump(h->entry, h->stack);
    }
    if (attempt)
        bootmode(0, ATTEMPT);
    jump(SWITCH_STOCK_ENTRY, 0);
}
