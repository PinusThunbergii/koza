/* The bench loads one contiguous blob from 0x20006000: its guard, this
 * entry and start/stop code, then zeros up to 0x2000a000 that become the caller's stack. Code
 * and state follow at 0x2000a000. The engine's RX slots start at 0x20018000, in
 * SRAM that a write and read-back test on T1 found real (docs/hardware.md). */
ENTRY(koza_usb_main)
MEMORY {
    START (rx) : ORIGIN = 0x20006400, LENGTH = 0x1400
    RAM (rwx) : ORIGIN = 0x2000a000, LENGTH = 0xe000
}
PHDRS { code PT_LOAD FLAGS(5); state PT_LOAD FLAGS(6); }
SECTIONS {
    /* The entry first, then code that runs only at start and stop, which
     * fits below the caller's stack and leaves room for state above. */
    .entry : {
        KEEP(*(.entry))
        *(.text.t1_analog_* .text.t1_dre_* .text.ispi_* .text.engine_start .text.engine_stop)
        *(.text.output_start .text.output_stop .text.loader_state .text.pmu .text.mic)
        *(.text.start_dma .text.teardown .text.baseline)
        *(.text.t1_begin .text.t1_restore .text.port_start .text.memtest)
    } > START :code
    .text : {
        *(.text*) *(.rodata*)
        . = ALIGN(4);
    } > RAM :code
    /* Include zeroed state in the transfer. There is no C runtime startup. */
    .data : {
        LONG(0)
        *(.data*) *(.bss*) *(COMMON)
        . = ALIGN(4);
    } > RAM :state
    ASSERT((koza_usb_main & ~1) == ORIGIN(START), "Unexpected RAM entry")
}
