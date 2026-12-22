#ifndef KOZA_BES3005_FLASH_AREA_H
#define KOZA_BES3005_FLASH_AREA_H
// Where Koza may erase and program flash (memory_map.h). Pure: no MMIO, so
// the host tests include it. The update loader, slot A with the stock
// firmware, the codec calibration and the factory data are never writable.
#include <stdbool.h>
#include <stdint.h>
#include "memory_map.h"

enum flash_area {
    FLASH_AREA_NONE,
    FLASH_AREA_IMAGE,    // the two Koza image slots
    FLASH_AREA_SETTINGS, // Koza's settings sector
    FLASH_AREA_SWITCH,   // the first sector of slot B, the flash switch
    FLASH_AREA_MARKER,   // the slot marker sector
};

// The area holding all of [offset, offset + length), or FLASH_AREA_NONE if
// the range is empty, wraps or crosses an area's end.
static inline enum flash_area flash_area_of(uint32_t offset, uint32_t length) {
    static const struct {
        uint32_t start, size;
        enum flash_area area;
    } areas[] = {
        {MEM_FLASH_KOZA, 2u * MEM_FLASH_KOZA_SIZE, FLASH_AREA_IMAGE},
        {MEM_FLASH_SETTINGS, 0x1000u, FLASH_AREA_SETTINGS},
        {MEM_FLASH_SLOT_B, 0x1000u, FLASH_AREA_SWITCH},
        {MEM_FLASH_MARKER, 0x1000u, FLASH_AREA_MARKER},
    };
    if (!length || offset + length < offset)
        return FLASH_AREA_NONE;
    for (unsigned i = 0; i < sizeof areas / sizeof areas[0]; i++)
        if (offset >= areas[i].start && offset - areas[i].start < areas[i].size &&
            length <= areas[i].size - (offset - areas[i].start))
            return areas[i].area;
    return FLASH_AREA_NONE;
}

// The switch and the marker decide what starts at power-up. Only a Koza that
// the download loader started (the RAM build) may write them, never one that
// the switch itself started.
static inline bool flash_area_writable(enum flash_area area, bool boot_areas) {
    return area == FLASH_AREA_IMAGE || area == FLASH_AREA_SETTINGS ||
           (boot_areas && (area == FLASH_AREA_SWITCH || area == FLASH_AREA_MARKER));
}

_Static_assert(MEM_FLASH_KOZA_1 == MEM_FLASH_KOZA + MEM_FLASH_KOZA_SIZE, "image slots adjoin");
_Static_assert(MEM_FLASH_KOZA_1 + MEM_FLASH_KOZA_SIZE <= MEM_FLASH_SETTINGS,
               "image slots end below the settings");
_Static_assert(MEM_FLASH_SETTINGS + 0x1000 <= MEM_FLASH_CALIBRATION, "settings below calibration");
_Static_assert(MEM_FLASH_SLOT_B >= MEM_FLASH_SLOT_A + 0x28000, "slot A below the switch");
#endif
