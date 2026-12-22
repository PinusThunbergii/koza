// The entry when tools/flash.py starts the RAM build through the download
// loader (docs/flashing.md). The loader calls it on its own stack, with its
// own interrupts enabled and its own vector table; Koza polls and enables
// nothing, and must not share the hardware with those handlers. So: our own
// stack, every interrupt and SysTick off, then the session. The session ends
// with a reset: the loader's state is gone by then.
#ifndef KOZA_STANDALONE
#include "../platform/bes3005/boot/boot.h"
#include "../platform/bes3005/memory_map.h"

void koza_usb_main(void);
__attribute__((noreturn, used)) void koza_loader_main(void);
void koza_loader_entry(void);

void koza_loader_main(void) {
    __asm volatile("cpsid i");
    for (unsigned i = 0; i < 8; i++) {
        BOOT_REG(0xe000e180u + 4 * i) = 0xffffffffu; // NVIC ICER: disable
        BOOT_REG(0xe000e280u + 4 * i) = 0xffffffffu; // NVIC ICPR: clear pending
    }
    BOOT_REG(0xe000e010u) = 0; // SysTick off
    __asm volatile("dsb\nisb\ncpsie i");
    koza_usb_main();
    chip_reset();
}

__attribute__((section(".loader_entry"), naked, noreturn, used)) void koza_loader_entry(void) {
    __asm volatile("ldr r0, =%c0\n"
                   "msr msp, r0\n"
                   "b koza_loader_main\n"
                   ".ltorg\n" ::"i"(MEM_STACK_TOP));
}
#endif
