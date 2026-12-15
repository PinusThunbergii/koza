/* Virtual test window, not a production boot image. */
ENTRY(reset_handler)
MEMORY {
    CODE (rx) : ORIGIN = 0x20004000, LENGTH = 16K
    DATA (rw) : ORIGIN = 0x20008000, LENGTH = 14K
    STACK (rw) : ORIGIN = 0x2000B800, LENGTH = 2K
}
_stack_top = ORIGIN(STACK) + LENGTH(STACK);
SECTIONS {
    .vectors : { KEEP(*(.vectors)) } > CODE
    .text : { *(.text*) *(.rodata*) } > CODE
    .ARM.exidx : { *(.ARM.exidx*) } > CODE
    .probe 0x20006000 : { KEEP(*(.probe)) } > CODE
    ASSERT(SIZEOF(.probe) > 0 && SIZEOF(.probe) <= 256, "Unexpected probe size")
    .mailbox (NOLOAD) : { KEEP(*(.mailbox)) } > DATA
    .data : { *(.data*) } > DATA
    .bss (NOLOAD) : {
        . = ALIGN(4);
        _zero_begin = .;
        *(.bss*) *(COMMON)
        . = ALIGN(4);
        _zero_end = .;
    } > DATA
    .stack (NOLOAD) : { . += LENGTH(STACK); } > STACK
    ASSERT(_zero_end <= ORIGIN(STACK), "RAM exhausted: stack overlap")
    ASSERT(SIZEOF(.vectors) == 64, "Expected 16 core exception vectors")
}
