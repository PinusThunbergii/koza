#include "pads.h"
#include "../../platform/bes3005/start.h"

// GPIO-06. Only valid under exclusive ownership in the measured loader state.
enum { DATA = 0, DIR = 1, MUX = 1, DOMAIN = 2, UP = 11, DOWN = 12, LEDS = 14, KEY = 16 };
static bool idle(struct t1_ports p) {
    return p.gpio[DIR] == 0 && p.gpio[DATA] == 0 && p.pads[MUX] == 0xffffffu &&
           p.pads[DOMAIN] == 0x3fu && p.pads[UP] == 0xc0u && p.pads[DOWN] == 0;
}

KOZA_START bool t1_restore(struct t1_ports p) {
    p.gpio[DATA] = 0;
    p.gpio[DIR] = 0;
    p.pads[MUX] = 0xffffffu;
    p.pads[DOWN] = 0;
    p.pads[UP] = 0xc0u;
    p.pads[DOMAIN] = 0x3fu;
    return idle(p);
}

KOZA_START bool t1_begin(struct t1_ports p) {
    if (!idle(p))
        return false;
    p.pads[DOMAIN] = 0x31u;
    p.pads[UP] = 0xc0u | KEY;
    p.pads[DOWN] = LEDS;
    p.pads[MUX] = 0xf0000fu;
    if (p.pads[DOMAIN] == 0x31u && p.pads[UP] == 0xd0u && p.pads[DOWN] == LEDS &&
        p.pads[MUX] == 0xf0000fu) {
        p.gpio[DIR] = LEDS;
        if (p.gpio[DIR] == LEDS)
            return true;
    }
    (void)t1_restore(p);
    return false;
}
