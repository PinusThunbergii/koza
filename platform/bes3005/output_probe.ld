ENTRY(koza_output_probe)
MEMORY { CALL (rx) : ORIGIN = 0x20006000, LENGTH = 0x1800 }
SECTIONS {
    .text : {
        KEEP(*(.entry))
        *(.text*) *(.rodata*)
        LONG(0)
        *(.data*) *(.bss*) *(COMMON)
        . = ALIGN(4);
    } > CALL
    ASSERT((koza_output_probe & ~1) == ORIGIN(CALL), "Unexpected entry")
    ASSERT(SIZEOF(.text) + 128 <= LENGTH(CALL), "Reserve return wrapper")
}
