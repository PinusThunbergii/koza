/* T1 (BES3005) memory map: the one place for the RAM and flash addresses.
 * Read by the C sources, by the linker scripts (headset.lds and switch.lds,
 * run through the C preprocessor) and by tools/memory_map.py. Plain
 * #defines with bare numbers, so that the linker can read them too.
 *
 * SRAM, 160 KB from 0x20000000 (docs/hardware.md), in address order:
 *
 *   0x20005000  flash switch code, copied from slot B       0xc00
 *   0x20005c00  flash switch trail                          32 bytes
 *   0x20006000  flash switch stack top; the bench's guard; image start
 *   0x20006400  image entry (koza_usb_main) and start code   .entry
 *   ...         caller's stack, down from 0x2000a000         at least 8 KB
 *   0x2000a000  image code
 *   0x20012000  switch trail copy, a gap in the image        32 bytes
 *   0x20012020  image state (.data, .bss)
 *   0x20018000  engine RX slots (capture DMA), not in the image
 *   0x2001fff0  switch trail copy                           32 bytes
 *   0x20020100  work area (spectral suppression), not in the image
 *   0x20023f00  switch trail copy                           32 bytes
 *   0x20026400  high-speed bring-up trail                   16 words
 *   0x20026c00  Koza trail (standalone builds)              169 words
 *   0x20026f00  switch trail copy                           32 bytes
 *
 * 0x20026400-0x20026f1f survives the stock firmware's start, so the trails
 * there can be read after a reset into stock (docs/standalone-boot.md). */
#ifndef KOZA_MEMORY_MAP_H
#define KOZA_MEMORY_MAP_H

#define MEM_SRAM 0x20000000
#define MEM_SRAM_END 0x20028000
// The same SRAM on the code bus: faster instruction fetch (docs/hardware.md).
#define MEM_SRAM_CODE 0x00200000

#define MEM_SWITCH_CODE 0x20005000
#define MEM_SWITCH_CODE_SIZE 0xc00
#define MEM_SWITCH_TRAIL 0x20005c00
#define MEM_SWITCH_STACK 0x20006000

/* The image: loaded by the bench, or copied out of flash by the switch. */
#define MEM_IMAGE 0x20006000
#define MEM_ENTRY 0x20006400
#define MEM_ENTRY_SIZE 0x1400
#define MEM_STACK_TOP 0x2000a000
#define MEM_STACK_MIN 0x2000
#define MEM_CODE 0x2000a000
#define MEM_CODE_SIZE 0x8000
#define MEM_STATE 0x20012020
#define MEM_IMAGE_END 0x20018000

/* Outside the image, filled at run time. */
#define MEM_RX_SLOTS 0x20018000
#define MEM_RX_SLOTS_SIZE 0x7800
#define MEM_WORK 0x20020100
#define MEM_WORK_SIZE 0x3e00
#define MEM_HS_TRAIL 0x20026400
#define MEM_HS_TRAIL_WORDS 16
#define MEM_KOZA_TRAIL 0x20026c00
#define MEM_KOZA_TRAIL_WORDS 169

/* Copies of the switch trail, written after the image is copied and checked. */
#define MEM_SWITCH_TRAIL_SIZE 32
#define MEM_SWITCH_TRAIL_1 0x2001fff0
#define MEM_SWITCH_TRAIL_2 0x20023f00
#define MEM_SWITCH_TRAIL_3 0x20026f00
#define MEM_SWITCH_TRAIL_4 0x20012000

/* Flash, 512 KB. Offsets; the switch reads through the data alias and runs
 * from the execute alias. Slot A holds the stock firmware.
 *
 *   0x00000  update loader                     never written by Koza
 *   0x05000  slot marker sector (BBBB at 0x5004: start slot B)
 *   0x06000  slot A: stock firmware             never written by Koza
 *   0x2e000  slot B: the flash switch (first sector; the rest is the old
 *            factory copy, unused)
 *   0x51000  Koza image slot 0                  0x15000
 *   0x66000  Koza image slot 1                  0x15000
 *   0x7c000  Koza settings                      one sector
 *   0x7d000  codec calibration, factory data    never written by Koza */
#define MEM_FLASH_EXEC 0x0c000000
#define MEM_FLASH_DATA 0x3c000000
#define MEM_FLASH_UNCACHED 0x38000000
#define MEM_FLASH_SLOT_A 0x6000
#define MEM_FLASH_SLOT_B 0x2e000
#define MEM_FLASH_SLOT_B_SIZE 0x23000
#define MEM_FLASH_KOZA 0x51000
#define MEM_FLASH_KOZA_1 0x66000
#define MEM_FLASH_KOZA_SIZE 0x15000
#define MEM_FLASH_MARKER 0x5000
#define MEM_FLASH_MARKER_WORD 0x5004
#define MEM_FLASH_SETTINGS 0x7c000
#define MEM_FLASH_CALIBRATION 0x7d000
#define MEM_FLASH_SIZE 0x80000

#endif
