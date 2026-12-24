#include "ispi.h"
#include "start.h"
#include "regs.h"

enum {
    CR0 = 0,
    CR1 = 1,
    DR = 2,
    SR = 3,
    CPSR = 4,
    IMSC = 5,
    MIS = 7,
    DMACR = 9,
    FRAME = 0x180300, // 25-bit frames
    SR_IDLE = 3,      // TX FIFO empty and not full, RX empty, not busy
    SR_RESPONSE = 7,  // One response word waiting
    SR_RNE = 4,
    SR_MASK = 0x13,
    POLLS = 4096,
    STALE = 8,
};
static volatile uint32_t *const ispi = (volatile uint32_t *)BES_ISPI;
static uint32_t selected;

static bool wait_idle(void) {
    for (unsigned i = 0; i < POLLS; i++)
        if ((ispi[SR] & SR_MASK) == SR_IDLE)
            return true;
    return false;
}

static bool ready(void) {
    return ispi[CR0] == FRAME && ispi[CR1] == selected && !ispi[DMACR] && ispi[SR] == SR_IDLE;
}

// Every frame returns one word, writes included.
static bool frame(uint32_t word, uint32_t *response) {
    if (!ready())
        return false;
    ispi[DR] = word;
    unsigned i = 0;
    while (ispi[SR] != SR_RESPONSE)
        if (++i == POLLS)
            return false;
    *response = ispi[DR];
    return wait_idle() && ispi[SR] == SR_IDLE;
}

KOZA_START bool ispi_drain(void) {
    if (!wait_idle())
        return false;
    for (unsigned i = 0; i < STALE && (ispi[SR] & SR_RNE); i++)
        (void)ispi[DR];
    return ispi[SR] == SR_IDLE;
}

KOZA_START bool ispi_select(enum ispi_device device) {
    if (!ispi_drain())
        return false;
    ispi[CR1] = (uint32_t)device;
    selected = ispi[CR1];
    return selected == (uint32_t)device;
}

KOZA_START bool ispi_read(uint8_t reg, uint16_t *value) {
    uint32_t response;
    if (!frame((1u << 24) | ((uint32_t)reg << 16), &response) || response > 0xffffu)
        return false;
    *value = (uint16_t)response;
    return true;
}

KOZA_START bool ispi_write(uint8_t reg, uint16_t value) {
    uint32_t response;
    return frame(((uint32_t)reg << 16) | value, &response);
}

static bool phy_hs;
void ispi_phy_hs(bool on) {
    phy_hs = on;
}

KOZA_START bool ispi_phy_check(void) {
    uint16_t id = 0, mode = 0;
    // The high-speed PHY open leaves 0x01 at 0x70ef and 0x07 at 0x0008.
    const uint16_t want = phy_hs ? 0x70ef : 0x58f9, want_mode = phy_hs ? 0x0008 : 0x0088;
    const bool ok = selected == ISPI_PHY && ispi_read(0x01, &id) && id == want &&
                    ispi_read(0x07, &mode) && mode == want_mode;
    return ok;
}

KOZA_START bool ispi_begin(void) {
    if (ispi[CR0] != FRAME || ispi[CR1] != ISPI_PHY || ispi[CPSR] != 2 || ispi[IMSC] || ispi[MIS] ||
        ispi[DMACR])
        return false;
    selected = ISPI_PHY;
    return ispi_drain() && ispi_phy_check();
}

// Not KOZA_START: the start region is full.
bool ispi_setup(void) {
    const uint32_t cr1 = ispi[CR1];
    if (ispi[CR0] == FRAME && ispi[CPSR] == 2 && !ispi[IMSC] && !ispi[DMACR] &&
        (cr1 == ISPI_PMU || cr1 == ISPI_ANALOG || cr1 == ISPI_PHY)) {
        selected = cr1;
        return ispi_select(ISPI_PHY);
    }
    ispi[CR1] = 0;
    ispi[CR0] = FRAME;
    ispi[CPSR] = 2;
    ispi[IMSC] = 0;
    ispi[DMACR] = 0;
    ispi[CR1] = ISPI_PHY;
    selected = ispi[CR1];
    return selected == ISPI_PHY && ispi_drain();
}

uint32_t ispi_raw(unsigned index) {
    return index == DR ? 0 : ispi[index];
}
