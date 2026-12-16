ENTRY(interactive)
MEMORY { CALL (rx) : ORIGIN = 0x20006000, LENGTH = 1024 }
SECTIONS {
    .text : {
        KEEP(*(.text.startup))
        *(.text*)
        *(.rodata*)
        . = ALIGN(4);
    } > CALL
    .state : { *(.data*) *(.bss*) *(COMMON) } > CALL
    ASSERT(SIZEOF(.state) == 0, "Returning call requires stack-only state")
    ASSERT((interactive & ~1) == ORIGIN(CALL), "Unexpected entry")
}
