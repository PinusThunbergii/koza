#include "timer.h"
#include "timer0.h"
#ifdef KOZA_EQ_IRQ
#include "eq_irq.h"
#endif

#define WORD(address) (*(volatile uint32_t *)(address))
#define VECTOR_BASE WORD(0xe000ed08u)
#define STATUS WORD(0xe000ed04u)
#define CTRL WORD(0xe000e010u)
#define RELOAD WORD(0xe000e014u)
#define CURRENT WORD(0xe000e018u)
enum { VECTOR_COUNT = 256, STACK_GUARD = 0x43ab1792u };
extern volatile uint32_t vectors[VECTOR_COUNT];
extern volatile uint32_t stack_guard;
extern volatile uint32_t timestamps[4];
uint32_t irq_window(const volatile uint32_t *fallback);

static void sync_core(void) {
    __asm volatile("dsb\n isb" ::: "memory");
}

// The fixture supplies its saved table. External interrupts must be disabled on entry.
uint32_t irq_window(const volatile uint32_t *fallback) {
    const uint32_t original = VECTOR_BASE;
    const uint32_t banks = (WORD(0xe000e004u) & 15u) + 1u;
    if (!fallback || ((uintptr_t)fallback & 511u) || banks > 8u ||
        (STATUS & ((1u << 26) | (1u << 28))) || RELOAD || CURRENT)
        return 2;
    for (uint32_t i = 0; i < banks; ++i) {
        if (WORD(0xe000e100u + 4u * i))
            return 2;
    }
    const uint32_t control = CTRL & 7u;
    if (control & 3u)
        return 2;
    const uint32_t count = banks == 8u ? VECTOR_COUNT : 16u + banks * 32u;
    stack_guard = STACK_GUARD;
    for (uint32_t i = 0; i < count; ++i)
        vectors[i] = fallback[i];
    vectors[15] = (uint32_t)(uintptr_t)systick_handler;
#ifdef KOZA_EQ_IRQ
    vectors[16 + EQ_IRQ] = (uint32_t)(uintptr_t)eq_handler;
#endif
    sync_core();
    VECTOR_BASE = (uint32_t)(uintptr_t)vectors;
    sync_core();
    uint32_t result = 3;
    if (VECTOR_BASE == (uint32_t)(uintptr_t)vectors) {
#ifdef KOZA_EQ_IRQ
        timer_start();
        sync_core();
        result = eq_window();
#else
        uint32_t sample = 1;
        timestamps[0] = timer0_sample();
        timer_start();
        sync_core();
        for (uint32_t spins = 0; spins < 8000000u; ++spins) {
            const uint32_t ticks = timer_ms();
            if (ticks == 1u && sample == 1u) {
                timestamps[1] = timer0_sample();
                sample = 2;
            } else if (ticks == 64u && sample == 2u) {
                timestamps[2] = timer0_sample();
                sample = 3;
            } else if (ticks >= 320u) {
                timestamps[3] = timer0_sample();
                break;
            }
        }
#endif
        CTRL = control;
        sync_core();
        STATUS = 1u << 25;
        RELOAD = 0;
        CURRENT = 0;
        sync_core();
#ifndef KOZA_EQ_IRQ
        result = sample == 3u && timer_ms() == 320u ? 0x4b5a0140u : 4u;
#endif
    }
    VECTOR_BASE = original;
    sync_core();
    if (VECTOR_BASE != original || (CTRL & 7u) != control || CURRENT || RELOAD ||
        (STATUS & (1u << 26)))
        return 5;
    if (stack_guard != STACK_GUARD)
        return 6;
    return result;
}
