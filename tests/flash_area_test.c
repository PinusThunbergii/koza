#include "flash_area.h"
#include <assert.h>

int main(void) {
    // Image slots, both, and across the boundary between them.
    assert(flash_area_of(0x51000, 0x1000) == FLASH_AREA_IMAGE);
    assert(flash_area_of(0x65ff0, 0x20) == FLASH_AREA_IMAGE);
    assert(flash_area_of(0x7afff, 1) == FLASH_AREA_IMAGE);
    assert(flash_area_of(0x7b000, 1) == FLASH_AREA_NONE);
    assert(flash_area_of(0x50ffc, 8) == FLASH_AREA_NONE);
    // Settings, switch, marker; nothing past their one sector.
    assert(flash_area_of(0x7c000, 0x1000) == FLASH_AREA_SETTINGS);
    assert(flash_area_of(0x7c000, 0x1001) == FLASH_AREA_NONE);
    assert(flash_area_of(0x2e000, 0x1000) == FLASH_AREA_SWITCH);
    assert(flash_area_of(0x2f000, 16) == FLASH_AREA_NONE);
    assert(flash_area_of(0x5004, 4) == FLASH_AREA_MARKER);
    assert(flash_area_of(0x4ffc, 8) == FLASH_AREA_NONE);
    // Never: the update loader, slot A, the calibration, factory data, past the end.
    const unsigned never[] = {0x0,     0x4000,  0x6000,  0x1ba60, 0x2dff0,
                              0x7d000, 0x7e000, 0x7fff0, 0x80000};
    for (unsigned i = 0; i < sizeof never / sizeof never[0]; i++)
        assert(flash_area_of(never[i], 16) == FLASH_AREA_NONE);
    assert(flash_area_of(0x51000, 0) == FLASH_AREA_NONE);
    assert(flash_area_of(0xfffffff0u, 0x20) == FLASH_AREA_NONE);
    // The switch and the marker only with boot areas.
    assert(flash_area_writable(FLASH_AREA_IMAGE, false) &&
           flash_area_writable(FLASH_AREA_SETTINGS, false));
    assert(!flash_area_writable(FLASH_AREA_SWITCH, false) &&
           !flash_area_writable(FLASH_AREA_MARKER, false));
    assert(flash_area_writable(FLASH_AREA_SWITCH, true) &&
           flash_area_writable(FLASH_AREA_MARKER, true));
    assert(!flash_area_writable(FLASH_AREA_NONE, true));
    return 0;
}
