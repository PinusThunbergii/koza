/* The switch in slot B (flash 0x2e000), run through the execute alias:
 * the 32-byte boot header, then the entry, as the SDK lays out an image. */
ENTRY(koza_switch)
MEMORY {
    SLOT (rx) : ORIGIN = 0x0c02e000, LENGTH = 0x23000
}
SECTIONS {
    .boot_struct : { KEEP(*(.boot_struct)) . = 32; } > SLOT
    .text : {
        KEEP(*(.switch_entry))
        *(.text*) *(.rodata*)
        . = ALIGN(4);
    } > SLOT
    /DISCARD/ : { *(.data*) *(.bss*) *(COMMON) }
    ASSERT(SIZEOF(.boot_struct) == 32, "boot header must be 32 bytes")
    ASSERT(koza_switch == ORIGIN(SLOT) + 32 || (koza_switch & ~1) == ORIGIN(SLOT) + 32, "entry right after the header")
}
