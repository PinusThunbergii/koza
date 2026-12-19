/* The switch in slot B (flash 0x2e000), run through the execute alias:
 * the 16-byte boot header, then the entry, as both stock slots and the
 * update loader are laid out on T1. */
ENTRY(koza_switch)
MEMORY {
    SLOT (rx) : ORIGIN = 0x0c02e000, LENGTH = 0x23000
}
SECTIONS {
    .boot_struct : { KEEP(*(.boot_struct)) . = 16; } > SLOT
    .text : {
        KEEP(*(.switch_entry))
        *(.text*) *(.rodata*)
        . = ALIGN(4);
    } > SLOT
    /DISCARD/ : { *(.data*) *(.bss*) *(COMMON) }
    ASSERT(SIZEOF(.boot_struct) == 16, "boot header must be 16 bytes")
    ASSERT((koza_switch & ~1) == ORIGIN(SLOT) + 16, "entry right after the header")
}
