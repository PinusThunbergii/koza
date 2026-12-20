#ifndef KOZA_COLD_H
#define KOZA_COLD_H
// Start without the bench loader: bring the clocks and the USB PHY to the
// state the loader leaves (docs/journal/bring-up.md, "Boot through the
// switch"). Register names and sequences follow the SDK's BES3001 CMU and
// full-speed USB PHY notes. Each step is skipped when the state is already
// there, so a warm start is left alone.
#include <stdbool.h>
#include <stdint.h>

#include "../ispi.h"
#include "../timer0.h"

enum {
    COLD_SYS_CLK_ENABLE = 0x40000060u,
    COLD_SYS_CLK_DISABLE = 0x40000064u,
    COLD_SYS_DIV = 0x400000a8u,
    COLD_RSTN_DIV_SYS = 1u << 5,
    COLD_SEL_PLL_SYS = 1u << 8,
    COLD_BYPASS_DIV_SYS = 1u << 9,
    COLD_USB48M = 1u << 13,
    COLD_EN_PLLUSB = 1u << 18,
    COLD_PU_PLLUSB = 1u << 19,
    COLD_USB_SRC_MASK = 3u << 6, // SYS_DIV: 2 = USB PLL 48 MHz
    COLD_DIV_SYS_MASK = 3u,      // SYS_DIV: 1 as the loader leaves it
};
#define COLD_REG(a) (*(volatile uint32_t *)(a))

static inline void cold_wait(uint32_t ticks) {
    const uint32_t start = timer0_sample();
    while (start - timer0_sample() < ticks) {
    }
}

// The USB PLL on, USB from its 48 MHz output, the system clock from the PLL
// with divider 1, as the bench loader leaves them. Returns true if it
// changed anything.
static inline bool cold_clocks(void) {
    if (COLD_REG(COLD_SYS_CLK_ENABLE) & COLD_EN_PLLUSB)
        return false;
    COLD_REG(COLD_SYS_CLK_ENABLE) = COLD_PU_PLLUSB;
    cold_wait(16); // about 1 ms for the lock
    COLD_REG(COLD_SYS_CLK_ENABLE) = COLD_EN_PLLUSB;
    COLD_REG(COLD_SYS_CLK_ENABLE) = COLD_USB48M;
    uint32_t div = COLD_REG(COLD_SYS_DIV);
    div = (div & ~(uint32_t)(COLD_USB_SRC_MASK | COLD_DIV_SYS_MASK)) | (2u << 6) | 1u;
    COLD_REG(COLD_SYS_DIV) = div;
    COLD_REG(COLD_SYS_CLK_ENABLE) = COLD_RSTN_DIV_SYS;
    COLD_REG(COLD_SYS_CLK_DISABLE) = COLD_BYPASS_DIV_SYS;
    COLD_REG(COLD_SYS_CLK_ENABLE) = COLD_SEL_PLL_SYS;
    return true;
}

// The USB PHY: after the update loader only bit 0 of register 0x01 differs
// from the bench loader's PHY (0x58f8 against 0x58f9, read on T1). The SDK's
// full-speed open would also rewrite 0x06, 0x08 and 0x09, which the loader
// leaves elsewhere, so only that bit is set. Leaves ISPI_PHY selected.
static inline bool cold_phy(void) {
    if (!ispi_setup())
        return false;
    uint16_t r01;
    if (ispi_phy_check())
        return true;
    return ispi_read(0x01, &r01) && r01 == 0x58f8 && ispi_write(0x01, 0x58f9) && ispi_phy_check();
}

#ifdef KOZA_USB_HS
// High speed: USB from the PLL's 60 MHz output (SYS_DIV SEL_USB_SRC 0) and
// the USB host-side clock on, then the USB modules reset for 60 us, as the
// SDK's USB clock enable does with USB_HIGH_SPEED (HCLK 9 USBC, 12 USBH;
// OCLK bits count from O_SLEEP: 2 USB, 14 USB32K). The PLL must already run (cold_clocks).
static inline void cold_usb_hs_clocks(void) {
    enum { HCLK = 1u << 9 | 1u << 12, OCLK = 1u << 2 | 1u << 14 };
    COLD_REG(COLD_SYS_DIV) = COLD_REG(COLD_SYS_DIV) & ~(uint32_t)COLD_USB_SRC_MASK;
    COLD_REG(0x40000000u) = HCLK; // HCLK_ENABLE
    COLD_REG(0x40000010u) = OCLK; // OCLK_ENABLE
    COLD_REG(0x40000044u) = OCLK; // ORESET_SET
    COLD_REG(0x40000034u) = HCLK; // HRESET_SET
    cold_wait(2);
    COLD_REG(0x40000038u) = HCLK; // HRESET_CLR
    COLD_REG(0x40000048u) = OCLK; // ORESET_CLR
}

static inline bool cold_phy_set(uint8_t reg, uint16_t clear, uint16_t set) {
    uint16_t v;
    return ispi_read(reg, &v) && ispi_write(reg, (uint16_t)((v & ~clear) | set));
}

// Diagnostic words for high-speed bring-up, in RAM the stock firmware
// leaves alone; the bench reads them after the session.
#define COLD_HS_DIAG ((volatile uint32_t *)0x20026400u)

// The SDK's high-speed PHY open for a part without the DCO, on ISPI_PHY,
// after the PMU's USB digital PHY clock (PMU 0x21 bit 11) as its USB
// config enables it for high speed.
static inline bool cold_phy_hs(void) {
    if (!ispi_setup() || !ispi_select(ISPI_PMU) || !cold_phy_set(0x21, 0, 1u << 11))
        return false;
    uint16_t pmu21 = 0;
    (void)ispi_read(0x21, &pmu21);
    COLD_HS_DIAG[7] = pmu21;
    if (!ispi_select(ISPI_PHY))
        return false;
    bool ok = cold_phy_set(0x01, 1u << 0 | 1u << 4 | 1u << 11, 0) &&
              cold_phy_set(0x01, 0, 1u << 1 | 1u << 2 | 1u << 3 | 1u << 13) &&
              cold_phy_set(0x02, 0x1fu << 10, 0xcu << 10) && cold_phy_set(0x05, 0, 1u << 8) &&
              cold_phy_set(0x06, 0, 3u << 13) && cold_phy_set(0x07, 1u << 8, 0) &&
              cold_phy_set(0x08, 0xff, 3u << 4 | 1u << 6) && cold_phy_set(0x09, 1u << 0, 1u << 3) &&
              cold_phy_set(0x22, 0xf0, 3u << 10) && ispi_write(0x12, 0x0003);
    cold_wait(16);
    return ok && cold_phy_set(0x01, 0, 1u << 0) && cold_phy_set(0x13, 0xfu << 3, 4u << 3) &&
           ispi_phy_check();
}
#endif

// PMU and analog words that differ between a cold start and the bench
// loader's state on T1 (both read through ISPI by the standalone entry probe,
// 2026-12-20). The loader's values are those the stock firmware leaves.
struct cold_word {
    uint8_t reg;
    uint16_t value;
};
static const struct cold_word cold_pmu[] = {{0x32, 0x3303}, {0x34, 0x1b80}};
// Page 1 0x6e-0x71 and 0x89 also differ, but a write does not stick (read
// back on a power-up start on T1): status or calibration, left alone.
static const struct cold_word cold_page1[] = {
    {0x62, 0x70fd}, {0x65, 0x02a5}, {0x68, 0xa600}, {0x6c, 0x03ff}, {0x6d, 0x0000},
    {0x74, 0x0201}, {0x79, 0x00a0}, {0x83, 0x1c00}, {0x8a, 0x00e7}, {0x8c, 0x2607}};
static const struct cold_word cold_page0[] = {
    {0x61, 0x8000}, {0x62, 0x10ea}, {0x63, 0x6888}, {0x64, 0x8142}, {0x65, 0x0009},
    {0x66, 0x0094}, {0x67, 0x1000}, {0x68, 0x1900}, {0x69, 0x0100}, {0x6c, 0x2190},
    {0x70, 0x4100}, {0x71, 0x4000}, {0x76, 0x4085}, {0x7b, 0x887f}, {0x7c, 0x6484},
    {0x7e, 0x36a0}, {0x84, 0x8810}, {0x86, 0x8c00}, {0x88, 0x078f}, {0x89, 0x8000}};

// Write a table and read each word back; a bit per word that differs after.
static inline uint32_t cold_table(const struct cold_word *w, unsigned n) {
    uint32_t bad = 0;
    for (unsigned i = 0; i < n; i++) {
        uint16_t v = 0;
        if (!ispi_write(w[i].reg, w[i].value) || !ispi_read(w[i].reg, &v) || v != w[i].value)
            bad |= 1u << i;
    }
    return bad;
}

// Bring PMU and analog to the loader's words when page 0 shows a cold start
// (0x62 not 0x10ea), the PMU words always. Order: supplies, page 1, page 0. bad[0..2] get the
// PMU, page 1 and page 0 masks; returns false if nothing was needed.
static inline bool cold_analog(uint32_t bad[3]) {
    uint16_t v = 0;
    bad[0] = bad[1] = bad[2] = 0;
    // The PMU words differ after any start through the update loader.
    if (ispi_select(ISPI_PMU))
        bad[0] = cold_table(cold_pmu, sizeof cold_pmu / sizeof cold_pmu[0]);
    cold_wait(16);
    if (!ispi_select(ISPI_ANALOG) || !ispi_write(0x60, 0xa000) || !ispi_read(0x62, &v) ||
        v == 0x10ea) {
        (void)ispi_select(ISPI_PHY);
        return false;
    }
    if (ispi_select(ISPI_ANALOG) && ispi_write(0x60, 0xa010))
        bad[1] = cold_table(cold_page1, sizeof cold_page1 / sizeof cold_page1[0]);
    if (ispi_write(0x60, 0xa000))
        bad[2] = cold_table(cold_page0, sizeof cold_page0 / sizeof cold_page0[0]);
    (void)ispi_select(ISPI_PHY);
    return true;
}
#endif
