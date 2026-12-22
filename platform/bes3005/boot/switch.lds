/* The switch in slot B, entered through the execute alias: the 16-byte boot
 * header, then the entry, as both stock slots and the update loader are laid
 * out on T1. The entry copies the rest of the switch to RAM and runs it
 * there: from the bench's download loader, code fetched from flash ran at
 * about 50 us an instruction. Run through the C preprocessor: the addresses
 * are in platform/bes3005/memory_map.h. */
#include "memory_map.h"
ENTRY(koza_switch)
MEMORY {
    SLOT (rx) : ORIGIN = MEM_FLASH_EXEC + MEM_FLASH_SLOT_B, LENGTH = MEM_FLASH_SLOT_B_SIZE
    RAM (rwx) : ORIGIN = MEM_SWITCH_CODE, LENGTH = MEM_SWITCH_CODE_SIZE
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
    ASSERT(MEM_SWITCH_CODE + MEM_SWITCH_CODE_SIZE <= MEM_SWITCH_TRAIL &&
           MEM_SWITCH_TRAIL + MEM_SWITCH_TRAIL_SIZE <= MEM_SWITCH_STACK - 0x200,
           "the switch code, its trail and its stack overlap")
    ASSERT(MEM_FLASH_SLOT_B + MEM_FLASH_SLOT_B_SIZE <= MEM_FLASH_KOZA, "slot B runs into Koza")
}
