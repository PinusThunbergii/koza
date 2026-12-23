/* koza-headset image layout. Run through the C preprocessor with
 * platform/bes3005 on the include path: the addresses are in memory_map.h,
 * which also draws the whole map.
 *
 * The bench loads one contiguous blob from MEM_IMAGE: its guard, this entry
 * and start/stop code, then zeros up to MEM_STACK_TOP that become the
 * caller's stack. Code and state follow. The engine's RX slots start at
 * MEM_IMAGE_END, in SRAM that a write and read-back test on T1 found real
 * (docs/hardware.md). */
#include "memory_map.h"
ENTRY(koza_usb_main)
MEMORY {
    START (rx) : ORIGIN = MEM_ENTRY, LENGTH = MEM_ENTRY_SIZE
    /* The flash switch copies the image, checks it, and then leaves a trail
     * copy at MEM_SWITCH_TRAIL_4 (platform/bes3005/boot/switch.c): those 32
     * bytes are a gap between the code and the state. */
    RAM (rwx) : ORIGIN = MEM_CODE, LENGTH = MEM_CODE_SIZE
    STATE (rw) : ORIGIN = MEM_STATE, LENGTH = MEM_IMAGE_END - MEM_STATE
    /* START and RAM as the code bus sees them: the code runs there. */
    START_X (rx) : ORIGIN = MEM_ENTRY - MEM_SRAM + MEM_SRAM_CODE, LENGTH = MEM_ENTRY_SIZE
    RAM_X (rx) : ORIGIN = MEM_CODE - MEM_SRAM + MEM_SRAM_CODE, LENGTH = MEM_CODE_SIZE
    /* Free SRAM past the RX slots, filled at start (spectral suppression):
     * not in the image. */
    WORK (rw) : ORIGIN = MEM_WORK, LENGTH = MEM_WORK_SIZE
}
PHDRS { code PT_LOAD FLAGS(5); state PT_LOAD FLAGS(6); }
SECTIONS {
    /* The entry first, then the code marked KOZA_START, which runs at the
     * start and the end of a session and fits below the caller's stack. */
    .entry : {
        KEEP(*(.entry))
        *(.text.start) /* KOZA_START, platform/bes3005/start.h */
    } > START_X AT> START :code
    .text : {
        /* The download loader's way in (app/loader_entry.c), RAM build only. */
        KEEP(*(.loader_entry))
        *(.text*)
        . = ALIGN(4);
    } > RAM_X AT> RAM :code
    /* No unwinding: there are no exceptions and no C library. */
    /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) }
    /* Include zeroed state in the transfer. There is no C runtime startup. */
    .data : {
        LONG(0)
        *(.data*) *(.bss*) *(COMMON)
        . = ALIGN(4);
    } > STATE :state
    /* Constant data after the state, on the system bus, where the USB DMA
     * reads it; the code region has no room left. */
    .rodata : {
        *(.rodata*)
        . = ALIGN(4);
    } > STATE :state
    .work (NOLOAD) : { *(.work*) } > WORK

    ASSERT((koza_usb_main & ~1) == ORIGIN(START_X), "koza_usb_main must be the first byte")
    ASSERT(MEM_ENTRY >= MEM_IMAGE + 0x400, "room for the bench guard")
    ASSERT(ORIGIN(START) + SIZEOF(.entry) + MEM_STACK_MIN <= MEM_STACK_TOP,
           "the start code leaves less than MEM_STACK_MIN for the caller's stack")
    ASSERT(MEM_STACK_TOP <= MEM_CODE, "the stack runs into the code")
    ASSERT(MEM_CODE + MEM_CODE_SIZE == MEM_SWITCH_TRAIL_4 &&
           MEM_SWITCH_TRAIL_4 + MEM_SWITCH_TRAIL_SIZE == MEM_STATE,
           "the switch trail copy in the image must be the gap between code and state")
    ASSERT(MEM_SWITCH_STACK <= MEM_IMAGE, "the switch stack is below the image")
    ASSERT(MEM_RX_SLOTS >= MEM_IMAGE_END &&
           MEM_RX_SLOTS + MEM_RX_SLOTS_SIZE <= MEM_SWITCH_TRAIL_1, "RX slots overlap")
    ASSERT(MEM_SWITCH_TRAIL_1 + MEM_SWITCH_TRAIL_SIZE <= MEM_WORK &&
           MEM_WORK + MEM_WORK_SIZE <= MEM_SWITCH_TRAIL_2, "the work area overlaps a trail")
    ASSERT(MEM_SWITCH_TRAIL_2 + MEM_SWITCH_TRAIL_SIZE <= MEM_KOZA_TRAIL &&
           MEM_KOZA_TRAIL + 4 * MEM_KOZA_TRAIL_WORDS <= MEM_SWITCH_TRAIL_3,
           "the Koza trail overlaps a switch trail")
    ASSERT(MEM_SWITCH_TRAIL_3 + MEM_SWITCH_TRAIL_SIZE <= MEM_SRAM_END, "past the end of SRAM")
}
