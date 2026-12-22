// The flash switch: the firmware the update loader starts from slot B. It
// decides between the Koza image in free flash and the stock firmware in
// slot A, so that the stock firmware, and with it the download loader, stays
// reachable whatever Koza does. Facts: docs/codec-interface.md section 10;
// design: docs/standalone-boot.md.
#include "boot.h"
#include "flash_image.h"
#include "../memory_map.h"
#include <stdint.h>

#ifndef SWITCH_STOCK_ENTRY
// Slot A's entry through the execute alias: image start + the 16-byte
// header, as both stock slots and the update loader itself are laid out (T1).
#define SWITCH_STOCK_ENTRY ((MEM_FLASH_EXEC + MEM_FLASH_SLOT_A + 16u) | 1u)
#endif
enum {
    FLASH_DATA = MEM_FLASH_DATA,
    KOZA_OFFSET = MEM_FLASH_KOZA,
    KOZA_OFFSET_1 = MEM_FLASH_KOZA_1,
    // Our own stack, below Koza's RAM, so that copying Koza cannot overwrite
    // the stack the update loader left, wherever that is.
    SWITCH_STACK = MEM_SWITCH_STACK,
};
_Static_assert(KOZA_IMAGE_RAM_LOW == MEM_IMAGE && KOZA_IMAGE_RAM_HIGH == MEM_IMAGE_END,
               "core/flash_image.h and memory_map.h disagree on the image RAM");
#define REG(a) (*(volatile uint32_t *)(a))
#define PAD_MUX REG(0x4000d004u)
#define PAD_DOMAIN REG(0x4000d008u)
#define PAD_UP REG(0x4000d02cu)
#define GPIO_IN REG(0x40001050u)

struct boot_struct {
    uint32_t magic;
    uint16_t security, version;
    uint32_t reserved, build_info;
};
// The update loader checks only the magic (T1).
__attribute__((section(".boot_struct"), used)) static const struct boot_struct header = {
    .magic = 0xbe57ec1cu};

static void spin(uint32_t loops) {
    for (volatile uint32_t i = 0; i < loops; i++) {
    }
}

// Diagnostic trail: why the switch chose what it chose, at a few RAM
// addresses that the next start may leave alone, read back through the bench.
enum { TRAIL_MAGIC = 0x4b5a4231u }; // "1BZK"
// Fixed RAM below the switch's stack: the switch has no .bss.
#define trail ((volatile uint32_t *)MEM_SWITCH_TRAIL)
static void leave_trail(void) {
    static const uint32_t at[] = {MEM_SWITCH_TRAIL_1, MEM_SWITCH_TRAIL_2, MEM_SWITCH_TRAIL_3,
                                  MEM_SWITCH_TRAIL_4};
    trail[0] = TRAIL_MAGIC;
    for (unsigned a = 0; a < sizeof at / sizeof at[0]; a++)
        for (unsigned i = 0; i < MEM_SWITCH_TRAIL_SIZE / 4; i++)
            REG(at[a] + 4 * i) = trail[i];
}

static bool key_held(void) {
#ifdef SWITCH_NO_KEY
    return false;
#endif
    // GPIO4 as a GPIO with its pull-up, as Koza sets it, then put back what
    // the loader left, so the stock firmware starts in the state it expects.
    const uint32_t mux = PAD_MUX, domain = PAD_DOMAIN, up = PAD_UP;
    PAD_MUX = mux & ~0xf0000u;
    PAD_DOMAIN = 0x31u;
    PAD_UP = up | 0x10u;
    spin(20000);
    unsigned low = 0;
    trail[3] = GPIO_IN;
    for (unsigned i = 0; i < 16; i++) {
        low += !(GPIO_IN & 0x10u);
        spin(2000);
    }
    trail[2] = low;
    trail[5] = mux;
    trail[6] = REG(0x40000008u); // CMU PCLK_ENABLE
    PAD_UP = up;
    PAD_DOMAIN = domain;
    PAD_MUX = mux;
    return low == 16;
}

// Whatever started the switch may have left interrupts enabled, with its own
// handlers: the bench's download loader runs its USB this way. Koza polls and
// enables nothing, and must not share the hardware with those handlers.
static void quiet(void) {
    __asm volatile("cpsid i");
    for (unsigned i = 0; i < 8; i++) {
        REG(0xe000e180u + 4 * i) = 0xffffffffu; // NVIC ICER: disable
        REG(0xe000e280u + 4 * i) = 0xffffffffu; // NVIC ICPR: clear pending
    }
    REG(0xe000e010u) = 0; // SysTick off
    __asm volatile("dsb\nisb\ncpsie i");
}

__attribute__((noreturn)) static void jump(uint32_t entry, uint32_t stack) {
    if (stack)
        __asm volatile("msr msp, %0" ::"r"(stack));
    ((void (*)(void))entry)();
    for (;;) {
    }
}

__attribute__((noreturn, used)) void switch_main(void);
void koza_switch(void);

// The entry, right after the header: move to our own stack, copy the rest of
// the switch to RAM (switch.lds) and continue there.
__attribute__((section(".switch_entry"), naked, noreturn, used)) void koza_switch(void) {
    __asm volatile("ldr r0, =%c0\n"
                   "msr msp, r0\n"
                   "ldr r0, =__switch_flash\n"
                   "ldr r1, =__switch_ram\n"
                   "ldr r2, =__switch_ram_end\n"
                   "1: cmp r1, r2\n"
                   "bhs 2f\n"
                   "ldr r3, [r0], #4\n"
                   "str r3, [r1], #4\n"
                   "b 1b\n"
                   "2: ldr r0, =switch_main\n"
                   "bx r0\n"
                   ".ltorg\n" ::"i"(SWITCH_STACK));
}

// Read one slot's header, then its payload straight to the load address;
// the payload CRC is computed over the RAM copy. Flash is read in words:
// reads were slow from the bench's download loader (14 s for byte reads).
static uint32_t header_at(uint32_t offset, struct koza_image_header *h) {
    const uint32_t *from = (const uint32_t *)(FLASH_DATA + offset);
    const uint32_t size = koza_header_read(from, h);
    return size && koza_header_valid(h) ? size : 0;
}

static bool load(uint32_t offset, const struct koza_image_header *h, uint32_t size) {
    const uint32_t *from = (const uint32_t *)(FLASH_DATA + offset + size);
    uint32_t *to = (uint32_t *)h->load;
    for (uint32_t i = 0; i < h->length / 4; i++)
        to[i] = from[i];
    return h->crc == koza_crc32(0, (const uint8_t *)h->load, h->length);
}

void switch_main(void) {
    const bool attempt = boot_mode() & BOOT_ATTEMPT;
    const bool key = key_held();
    // Two slots; the newer usable header first, the other if its payload is
    // bad. Both are checked whatever the key and the attempt bit say, so that
    // the trail records them; copying costs the stock firmware nothing.
    static const uint32_t slot_at[2] = {KOZA_OFFSET, KOZA_OFFSET_1};
    struct koza_image_header h[2];
    const uint32_t size[2] = {header_at(slot_at[0], &h[0]), header_at(slot_at[1], &h[1])};
    const unsigned first =
        koza_slot_first(size[0] != 0, h[0].sequence, size[1] != 0, h[1].sequence);
    unsigned slot = first;
    bool ok = size[slot] && load(slot_at[slot], &h[slot], size[slot]);
    if (!ok && size[1u - first]) {
        slot = 1u - first;
        ok = load(slot_at[slot], &h[slot], size[slot]);
    }
    // Bits: 0 attempt, 1 key, 2 a usable header, 3 image good, 4 slot 1
    // chosen, 5 slot 0 header usable, 6 slot 1 header usable.
    trail[1] = (uint32_t)attempt | (uint32_t)key << 1 | (uint32_t)(size[slot] != 0) << 2 |
               (uint32_t)ok << 3 | (uint32_t)slot << 4 | (uint32_t)(size[0] != 0) << 5 |
               (uint32_t)(size[1] != 0) << 6;
    trail[4] = h[slot].sequence;
    trail[7] = boot_mode();
    leave_trail();
    if (switch_decide(key, attempt, ok) == SWITCH_KOZA) {
        // Koza clears ATTEMPT once it is healthy; a hang before that ends in
        // the watchdog reset, and the next start goes to stock.
        boot_mode_change(BOOT_ATTEMPT, 0);
        quiet();
        watchdog_start();
        jump(h[slot].entry, h[slot].stack);
    }
    if (attempt)
        boot_mode_change(0, BOOT_ATTEMPT);
    jump(SWITCH_STOCK_ENTRY, 0);
}
