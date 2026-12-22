#include "dre.h"
#include "../../platform/bes3005/start.h"
#include "calibration.h"
#include "../../platform/bes3005/memory_map.h"
#include "../../platform/bes3005/regs.h"
#include <stddef.h>
#include <stdint.h>

static volatile uint32_t *const codec = (volatile uint32_t *)BES_CODEC;
static const volatile uint8_t *const record =
    (const volatile uint8_t *)(MEM_FLASH_DATA + MEM_FLASH_CALIBRATION);

// Offset, loader value, active value (docs/codec-interface.md section 3).
static const struct {
    uint16_t offset;
    uint32_t loader, active;
} words[] = {
    {0x0c8, 0xf000, 0x8f514},
    {0x0cc, 0xf000, 0x8f514},
    {0x0d0, 0, 0x10000808},
    {0x0d8, 0, 0x10000808},
    {0x0d4, 0, 0x3000},
    {0x0dc, 0, 0x3000},
    {0x17c, 0x74ddacc, 0x63f5acc},
    {0x1a4, 0x74ddacc, 0x63f5acc},
    {0x1a8, 0, 0x098c},
    {0x1c8, 0, 0x17d5},
    {0x1c4, 0, 0x04430000},
    {0x1e4, 0, 0x20d80000},
};
// Read only: must hold these values before, during and after a session.
static const struct {
    uint16_t offset;
    uint32_t value;
} fixed[] = {{0x160, 0x22e4800}, {0x188, 0x22e4800}, {0x180, 0}, {0x184, 0}};

static volatile uint32_t *reg(uint16_t offset) {
    return codec + offset / 4;
}

static void settle(void) {
    __asm volatile("dsb" ::: "memory");
    for (unsigned i = 0; i < 500; i++)
        __asm volatile("nop");
}

static bool all(bool active) {
    for (size_t i = 0; i < sizeof words / sizeof words[0]; i++)
        if (*reg(words[i].offset) != (active ? words[i].active : words[i].loader))
            return false;
    for (size_t i = 0; i < sizeof fixed / sizeof fixed[0]; i++)
        if (*reg(fixed[i].offset) != fixed[i].value)
            return false;
    return true;
}

KOZA_START bool t1_dre_unit(void) {
    uint8_t copy[T1_RECORD_BYTES];
    for (size_t i = 0; i < sizeof copy; i++)
        copy[i] = record[i];
    const uint32_t stored = (uint32_t)copy[4] | ((uint32_t)copy[5] << 8) |
                            ((uint32_t)copy[6] << 16) | ((uint32_t)copy[7] << 24);
    return t1_check_record(copy, sizeof copy) == T1_RECORD_MATCH && stored == T1_UNIT_CRC;
}

static bool write_all(bool active) {
    for (size_t i = 0; i < sizeof words / sizeof words[0]; i++)
        *reg(words[i].offset) = active ? words[i].active : words[i].loader;
    settle();
    return all(active);
}

KOZA_START bool t1_dre_begin(void) {
    return all(false) && write_all(true);
}

KOZA_START bool t1_dre_enable(bool on) {
    volatile uint32_t *d0 = reg(0x0d0), *d1 = reg(0x0d8);
    const uint32_t base = 0x10000808u;
    if (on) {
        if (*d0 != base || *d1 != base)
            return false;
        *d0 = base | 1u;
        settle();
        if (*d0 != (base | 1u) || *d1 != base)
            return false;
        *d1 = base | 1u;
        settle();
        return *d1 == (base | 1u);
    }
    *d0 = base;
    *d1 = base;
    settle();
    return *d0 == base && *d1 == base;
}

KOZA_START bool t1_dre_end(void) {
    return write_all(false);
}
