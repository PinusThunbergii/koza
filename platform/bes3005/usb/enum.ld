ENTRY(koza_usb_main)
MEMORY { RAM (rwx) : ORIGIN = 0x20006400, LENGTH = 0x3400 }
PHDRS { code PT_LOAD FLAGS(5); state PT_LOAD FLAGS(6); }
SECTIONS {
    .text : {
        KEEP(*(.entry))
        *(.text*) *(.rodata*)
        . = ALIGN(4);
    } > RAM :code
    /* Include zeroed state in the transfer. There is no C runtime startup. */
    .data : {
        LONG(0)
        *(.data*) *(.bss*) *(COMMON)
        . = ALIGN(4);
    } > RAM :state
    ASSERT((koza_usb_main & ~1) == ORIGIN(RAM), "Unexpected RAM entry")
}
