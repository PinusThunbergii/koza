ENTRY(koza_dma_pcm)
MEMORY { CALL (rx) : ORIGIN = 0x20006000, LENGTH = 0x6a0 }
SECTIONS {
    .text : {
        KEEP(*(.entry))
        *(.text*) *(.rodata*)
        . = ALIGN(4);
    } > CALL
    .state : { *(.data*) *(.bss*) *(COMMON) } > CALL
    ASSERT((koza_dma_pcm & ~1) == ORIGIN(CALL), "Unexpected entry")
    ASSERT(SIZEOF(.state) == 0, "No runtime initialization")
}
