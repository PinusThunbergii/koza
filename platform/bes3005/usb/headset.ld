/* The bench loads one contiguous blob from 0x20006000: its guard, this
 * entry, then zeros up to 0x2000a000 that become the caller's stack. Code
 * and state follow at 0x2000a000. The engine's RX slots start at 0x20010000. */
ENTRY(koza_usb_main)
MEMORY {
    START (rx) : ORIGIN = 0x20006400, LENGTH = 0x1400
    RAM (rwx) : ORIGIN = 0x2000a000, LENGTH = 0x6000
}
PHDRS { code PT_LOAD FLAGS(5); state PT_LOAD FLAGS(6); }
SECTIONS {
    .entry : { KEEP(*(.entry)) } > START :code
    .text : {
        *(.text*) *(.rodata*)
        . = ALIGN(4);
    } > RAM :code
    /* Include zeroed state in the transfer. There is no C runtime startup. */
    .data : {
        LONG(0)
        *(.data*) *(.bss*) *(COMMON)
        . = ALIGN(4);
    } > RAM :state
    ASSERT((koza_usb_main & ~1) == ORIGIN(START), "Unexpected RAM entry")
}
