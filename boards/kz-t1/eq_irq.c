#include "eq_irq.h"
#include "button.h"
#include "io.h"
#include "timer.h"

#define REG(addr) (*(volatile uint32_t *)(addr))
#define MUX REG(0x4000d004u)
#define PULL REG(0x4000d02cu)
#define ENABLE REG(0xe000e100u)
#define DISABLE REG(0xe000e180u)
#define PENDING REG(0xe000e200u)
#define CLEAR REG(0xe000e280u)
enum { KEY = 16u, LINE = 1u << EQ_IRQ, MAX_EVENTS = 256 };
static volatile uint32_t *const gpio = (volatile uint32_t *)0x40001000u;
enum {
    DIR = 1,
    SOURCE = 12,
    MASK = 13,
    EDGE = 14,
    POL = 15,
    STATUS = 16,
    RAW = 17,
    FILTER = 18,
    ACK = 19
};
static volatile uint32_t events;

void eq_handler(void) {
    if ((gpio[STATUS] & KEY) && events < MAX_EVENTS) {
        gpio[ACK] = KEY;
        ++events;
    } else {
        DISABLE = LINE;
        events = MAX_EVENTS + 1u;
    }
    __asm volatile("dsb" ::: "memory");
}

static bool idle(void) {
    return !(PENDING & LINE) && !(ENABLE & LINE) && !gpio[DIR] && !gpio[SOURCE] && !gpio[MASK] &&
           !gpio[EDGE] && !gpio[POL] && !gpio[STATUS] && !gpio[RAW] && !gpio[FILTER] &&
           MUX == 0xffffffu && PULL == 0xc0u;
}

#ifdef KOZA_EQ_SELFTEST
// Return the input to its measured loader function briefly. Never drive the pin.
extern volatile uint32_t timestamps[4];
static void stimulus(uint32_t tick) {
    switch (tick) {
    case 50:
    case 350:
    case 650:
        PULL = 0xc0u;
        MUX = 0xffffffu;
        break;
    case 250:
    case 550:
    case 900:
        PULL = 0xd0u;
        MUX = 0xf0ffffu;
        break;
    }
}
enum { WINDOW_MS = 1000 };
#else
enum { WINDOW_MS = 12000 };
#endif

#ifdef KOZA_EQ_WAKE
extern volatile uint32_t timestamps[4];
#define CURRENT REG(0xe000e018u)
#define ICSR REG(0xe000ed04u)

// Capture pending sources before exception entry acknowledges them.
// SysTick stays enabled as a periodic fallback. Never enter deep sleep.
static uint32_t wake_window(void) {
    if (REG(0xe000ed10u) & 6u)
        return 10;
    for (unsigned i = 0; i < 512; ++i) {
#ifdef KOZA_WAKE_STIMULUS
        // After two timer wakes, release the pull-up and return to the loader mux.
        if (timer_ms() == 200u) {
            PULL = 0xc0u;
            MUX = 0xffffffu;
        }
#endif
        __asm volatile("cpsid i" ::: "memory");
        uint32_t previous = events;
        uint32_t before = CURRENT;
        uint32_t prior = PENDING & LINE;
        __asm volatile("dsb\n wfi\n isb" ::: "memory");
        uint32_t after = CURRENT;
        uint32_t edge = PENDING & LINE;
        uint32_t tick = ICSR & (1u << 26);
        __asm volatile("cpsie i\n isb" ::: "memory");
        if (events > MAX_EVENTS)
            return 8;
        if (edge && !prior && !tick && before > after && before - after > 80000u &&
            events > previous) {
            timestamps[0] = before;
            timestamps[1] = after;
            timestamps[2] = timer_ms();
            timestamps[3] = events;
            return 0xb0000001u;
        }
        if (timer_ms() >= 12000u) {
            timestamps[2] = timer_ms();
            timestamps[3] = events;
            return 0xb0000000u;
        }
    }
    return 8;
}
#endif

uint32_t eq_window(void) {
    if (!idle())
        return 7;
    events = 0;
    PULL = 0xd0;
    MUX = 0xf0ffff;
    gpio[EDGE] = KEY;
    gpio[ACK] = KEY;
    gpio[SOURCE] = KEY;
    ENABLE = LINE;
#ifdef KOZA_EQ_WAKE
    uint32_t result = wake_window();
#else
    uint32_t accepted = 0, seen = 0, last = timer_ms(), first = last, result = 8;
    struct button key = {0};
    // Poll the input only while qualifying a candidate press or release.
    bool tracking = false;
    for (uint32_t budget = 190000000u; budget > 0; --budget) {
        uint32_t now = timer_ms();
        if (now == last)
            continue;
        if (now - last != 1u || events > MAX_EVENTS)
            break;
        last = now;
#ifdef KOZA_EQ_SELFTEST
        stimulus(now - first);
        if (board_pressed())
            ++timestamps[0];
        timestamps[1] |= gpio[RAW];
#endif
        uint32_t current = events;
        if (current != seen) {
            seen = current;
            tracking = true;
        }
        if (tracking) {
            if (button_sample(&key, board_pressed(), now))
                ++accepted;
            tracking = key.raw || key.stable;
        }
        if (now - first >= WINDOW_MS) {
            result = 0xa0000000u | (seen << 12) | accepted;
            break;
        }
    }
#endif
    DISABLE = LINE;
    __asm volatile("dsb\n isb" ::: "memory");
    gpio[SOURCE] = 0;
    gpio[ACK] = KEY;
    gpio[EDGE] = 0;
    MUX = 0xffffff;
    PULL = 0xc0;
    CLEAR = LINE;
    __asm volatile("dsb\n isb" ::: "memory");
    return idle() ? result : 9;
}
