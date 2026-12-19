/* The switch in slot B (flash 0x2e000), entered through the execute alias:
 * the 16-byte boot header, then the entry, as both stock slots and the
 * update loader are laid out on T1. The entry copies the rest of the switch to
 * RAM and runs it there: from the bench's download loader, code fetched from
 * flash ran at about 50 us an instruction. */
ENTRY(koza_switch)
MEMORY {
    SLOT (rx) : ORIGIN = 0x0c02e000, LENGTH = 0x23000
    RAM (rwx) : ORIGIN = 0x20005000, LENGTH = 0xc00
}
SECTIONS {
    .boot_struct : { KEEP(*(.boot_struct)) . = 16; } > SLOT
    .entry : { KEEP(*(.switch_entry)) . = ALIGN(4); } > SLOT
    .text : {
        __switch_ram = .;
        *(.text*) *(.rodata*)
        . = ALIGN(4);
        __switch_ram_end = .;
    } > RAM AT > SLOT
    __switch_flash = LOADADDR(.text);
    /DISCARD/ : { *(.data*) *(.bss*) *(COMMON) }
    ASSERT(SIZEOF(.boot_struct) == 16, "boot header must be 16 bytes")
    ASSERT((koza_switch & ~1) == ORIGIN(SLOT) + 16, "entry right after the header")
}
