#ifndef KOZA_BES3005_FLASH_H
#define KOZA_BES3005_FLASH_H
// Erasing and programming flash through the flash controller (v2 controller
// at 0x40140000, standard SPI NOR commands; docs/hardware.md). Each call only
// starts an operation or reads the status: the caller polls flash_busy() from
// its loop, so a 4 KB erase never blocks the audio loop. Koza runs from RAM,
// so the flash may be busy while it runs. Every address is an offset into the
// flash and must lie in a writable area (flash_area.h): the image slots and
// the settings, and in the RAM build also the switch and the slot marker.
#include <stdbool.h>
#include <stdint.h>
#include "memory_map.h"

enum {
    FLASH_SETTINGS = MEM_FLASH_SETTINGS, // one 4 KB sector below the codec calibration
    FLASH_SECTOR = 0x1000u,
    FLASH_PAGE = 0x100u,
    FLASH_FIFO = 16u, // TX FIFO bytes: one program command carries at most this
};
// The flash through its uncached alias, for reading back what was written.
#define FLASH_UNCACHED(offset) ((const volatile uint32_t *)(0x38000000u + (offset)))

// The controller is in a mode these commands assume: no continuous read and
// single-line commands. *mode and *timing get its mode and timing words.
bool flash_usable(uint32_t *mode, uint32_t *timing);
// Start erasing the 4 KB sector at offset.
bool flash_erase(uint32_t offset);
// Start programming count words (at most FLASH_FIFO bytes) at offset, inside
// one page.
bool flash_program(uint32_t offset, const uint32_t *words, unsigned count);
// The flash's status register (bit 0: write in progress), 0xff if the
// controller did not answer.
uint8_t flash_status(void);
// The operation started last is still running (or the status is unreadable).
bool flash_busy(void);
#endif
