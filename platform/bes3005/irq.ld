ENTRY(irq_call)
MEMORY { CALL (rwx) : ORIGIN = 0x20006000, LENGTH = 2560 }
PHDRS { code PT_LOAD FLAGS(5); state PT_LOAD FLAGS(6); }
SECTIONS {
    .text : {
        KEEP(*(.entry))
        *(.text*) *(.rodata*)
        . = ALIGN(4);
    } > CALL :code
    .workspace : {
        LONG(0)
        *(.bss*) *(COMMON)
        . = ORIGIN(CALL) + 0x3f0;
        timestamps = .;
        . += 16;
        . = ALIGN(1024);
        vectors = .;
        . += 1024;
        stack_guard = .;
        . += 512;
        _call_top = .;
    } > CALL :state
    ASSERT((irq_call & ~1) == ORIGIN(CALL), "Unexpected call entry")
    ASSERT((_call_top & 7) == 0, "Unaligned MSP")
}
