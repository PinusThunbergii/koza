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
#include "../memory_map.h"
#include "../regs.h"
#include "../timer0.h"

enum {
    COLD_RSTN_DIV_SYS = 1u << 5,
    COLD_SEL_PLL_SYS = 1u << 8,
    COLD_BYPASS_DIV_SYS = 1u << 9,
    COLD_USB48M = 1u << 13,
    COLD_EN_PLLUSB = 1u << 18,
    COLD_PU_PLLUSB = 1u << 19,
    COLD_USB_SRC_MASK = 3u << 6, // SYS_DIV: 2 = USB PLL 48 MHz
    COLD_DIV_SYS_MASK = 3u,      // SYS_DIV: 1 as the loader leaves it
};

static inline void cold_wait(uint32_t ticks) {
    const uint32_t start = timer0_sample();
    while (start - timer0_sample() < ticks) {
    }
}

// The USB PLL on, USB from its 48 MHz output, the system clock from the PLL
// with divider 1, as the bench loader leaves them. Returns true if it
// changed anything.
static inline bool cold_clocks(void) {
    if (BES_REG(BES_CMU_CLK_ENABLE) & COLD_EN_PLLUSB)
        return false;
    BES_REG(BES_CMU_CLK_ENABLE) = COLD_PU_PLLUSB;
    cold_wait(16); // about 1 ms for the lock
    BES_REG(BES_CMU_CLK_ENABLE) = COLD_EN_PLLUSB;
    BES_REG(BES_CMU_CLK_ENABLE) = COLD_USB48M;
    uint32_t div = BES_REG(BES_CMU_SYS_DIV);
    div = (div & ~(uint32_t)(COLD_USB_SRC_MASK | COLD_DIV_SYS_MASK)) | (2u << 6) | 1u;
    BES_REG(BES_CMU_SYS_DIV) = div;
    BES_REG(BES_CMU_CLK_ENABLE) = COLD_RSTN_DIV_SYS;
    BES_REG(BES_CMU_CLK_DISABLE) = COLD_BYPASS_DIV_SYS;
    BES_REG(BES_CMU_CLK_ENABLE) = COLD_SEL_PLL_SYS;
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

// USB high speed (docs/hardware.md, "USB high speed"): the stock firmware's
// bring-up, from the state the loader or cold_start leaves; the 60 MHz UTMI
// clock comes from the PHY, not from the CMU USB PLL.
// High-speed USB bring-up as the stock firmware does it (docs/hardware.md,
// "USB high speed"). The 60 MHz UTMI clock comes from the PHY, not from the
// CMU USB PLL.

static inline bool cold_phy_set(uint8_t reg, uint16_t clear, uint16_t set) {
    uint16_t v;
    return ispi_read(reg, &v) && ispi_write(reg, (uint16_t)((v & ~clear) | set));
}

// Diagnostic words for high-speed bring-up, in RAM the stock firmware
// leaves alone, so they can be read after a fall back to stock.
#define COLD_HS_DIAG ((volatile uint32_t *)MEM_HS_TRAIL)

// The words the high-speed bring-up changes, saved first so the session can
// hand back the full-speed state it found: a chip reset keeps them, and a
// full-speed start (Koza from flash) cannot enumerate in the high-speed state.
static const uint8_t cold_hs_pmu_regs[] = {0x21, 0x2c, 0x2b, 0x0b};
static const uint8_t cold_hs_phy_regs[] = {0x02, 0x05, 0x06, 0x07, 0x08, 0x09,
                                           0x12, 0x13, 0x18, 0x22, 0x01};
static struct {
    bool valid;
    uint32_t sys_div, usbif0, usbif8;
    uint16_t pmu[sizeof cold_hs_pmu_regs], phy[sizeof cold_hs_phy_regs];
} cold_hs_saved;

static inline bool cold_hs_save(void) {
    bool ok = ispi_select(ISPI_PMU);
    for (unsigned i = 0; ok && i < sizeof cold_hs_pmu_regs; i++)
        ok = ispi_read(cold_hs_pmu_regs[i], &cold_hs_saved.pmu[i]);
    ok = ok && ispi_select(ISPI_PHY);
    for (unsigned i = 0; ok && i < sizeof cold_hs_phy_regs; i++)
        ok = ispi_read(cold_hs_phy_regs[i], &cold_hs_saved.phy[i]);
    cold_hs_saved.sys_div = BES_REG(BES_CMU_SYS_DIV);
    cold_hs_saved.usbif0 = BES_REG(BES_USBIF);
    cold_hs_saved.usbif8 = BES_REG(BES_USBIF + 8u);
    cold_hs_saved.valid = ok;
    return ok;
}

// The reverse order: the PHY, the USB interface block, the PMU, then the USB
// clock source. PHY 0x01 bit 0 is held low while the words go back and set
// again a millisecond later, as the PHY open does, so the PHY starts over.
static inline void cold_hs_restore(void) {
    if (!cold_hs_saved.valid)
        return;
    enum { PHY_01 = sizeof cold_hs_phy_regs - 1 };
    const uint16_t r01 = cold_hs_saved.phy[PHY_01];
    if (ispi_select(ISPI_PHY)) {
        (void)cold_phy_set(0x01, 1u << 0, 0);
        for (unsigned i = 0; i < PHY_01; i++)
            (void)ispi_write(cold_hs_phy_regs[i], cold_hs_saved.phy[i]);
        (void)ispi_write(0x01, (uint16_t)(r01 & ~1u));
        cold_wait(16);
        (void)ispi_write(0x01, r01);
    }
    BES_REG(BES_USBIF) = cold_hs_saved.usbif0;
    BES_REG(BES_USBIF + 8u) = cold_hs_saved.usbif8;
    if (ispi_select(ISPI_PMU))
        for (unsigned i = sizeof cold_hs_pmu_regs; i-- > 0;)
            (void)ispi_write(cold_hs_pmu_regs[i], cold_hs_saved.pmu[i]);
    (void)ispi_select(ISPI_PHY);
    ispi_phy_hs(false);
    BES_REG(BES_CMU_SYS_DIV) = cold_hs_saved.sys_div;
    cold_hs_saved.valid = false;
}

// PMU for USB: the USB digital PHY clock (0x21 bit 11), USB11 supplied from
// vcore (0x2c: bit 10 off, bits 11 and 14 on), 0x2b bits 4:0, the USB LDO on
// in manual and low-power mode (0x0b |= 0x2700). Vcore is already at the
// 1.1 V codes on T1 (0x13 = 0x33aa, 0x08 = 0x2d7a).
static inline bool cold_pmu_usb_hs(void) {
    return ispi_select(ISPI_PMU) && cold_phy_set(0x21, 0, 1u << 11) &&
           cold_phy_set(0x2c, 1u << 10, 1u << 11 | 1u << 14) && cold_phy_set(0x2b, 0, 0x1f) &&
           cold_phy_set(0x0b, 0, 0x2700);
}

// Analog page 1 register 0x6b, bit 9: set while the chip runs from the DCO.
static inline bool cold_dco_running(bool *dco) {
    uint16_t v = 0;
    const bool ok = ispi_select(ISPI_ANALOG) && ispi_write(0x60, 0xa010) && ispi_read(0x6b, &v);
    const bool back = ispi_write(0x60, 0xa000);
    *dco = (v & (1u << 9)) != 0;
    return ok && back;
}

// USB clocks: device mode (SYS_DIV bit 9), the PHY's DCO-960M select (PHY
// 0x18 bit 2), SEL_USB_SRC 0, then the USB modules on and reset for two
// ticks (HCLK 9 USBC, 12 USBH; OCLK 2 USB, 14 USB32K).
static inline bool cold_usb_hs_clocks(void) {
    enum { HCLK = 1u << 9 | 1u << 12, OCLK = 1u << 2 | 1u << 14 };
    BES_REG(BES_CMU_SYS_DIV) = BES_REG(BES_CMU_SYS_DIV) | 1u << 9;
    if (!ispi_select(ISPI_PHY) || !cold_phy_set(0x18, 0, 1u << 2))
        return false;
    BES_REG(BES_CMU_SYS_DIV) = BES_REG(BES_CMU_SYS_DIV) & ~(uint32_t)COLD_USB_SRC_MASK;
    BES_REG(BES_CMU_HCLK_ENABLE) = HCLK;
    BES_REG(BES_CMU_OCLK_ENABLE) = OCLK;
    BES_REG(BES_CMU_ORESET_SET) = OCLK;
    BES_REG(BES_CMU_HRESET_SET) = HCLK;
    cold_wait(2);
    BES_REG(BES_CMU_HRESET_CLR) = HCLK;
    BES_REG(BES_CMU_ORESET_CLR) = OCLK;
    return true;
}

// The PHY open for high speed. From the loader's state it leaves 0x01 at
// 0x70ef and 0x07 at 0x0008.
static inline bool cold_phy_hs(void) {
    bool dco = false;
    if (!ispi_select(ISPI_PHY))
        return false;
    bool ok = cold_phy_set(0x01, 1u << 0 | 1u << 4 | 1u << 11, 0) &&
              cold_phy_set(0x01, 0, 1u << 1 | 1u << 2 | 1u << 13) &&
              cold_phy_set(0x02, 0x3fu << 10, 4u << 10) && cold_phy_set(0x05, 0, 1u << 8) &&
              cold_phy_set(0x06, 0, 3u << 13) && cold_phy_set(0x07, 0x0ff0, 0) &&
              cold_phy_set(0x08, 0xff, 0x70) && cold_phy_set(0x09, 0, 1u << 0 | 1u << 3) &&
              cold_phy_set(0x22, 0xf0, 3u << 10) && ispi_write(0x12, 0x0003);
    cold_wait(16);
    ok = ok && cold_phy_set(0x01, 0, 1u << 0) && cold_dco_running(&dco) && ispi_select(ISPI_PHY) &&
         cold_phy_set(0x18, dco ? 0 : 1u << 2, dco ? 1u << 2 : 0) &&
         cold_phy_set(0x13, 0xfu << 3, 2u << 3);
    uint16_t r18 = 0;
    (void)ispi_read(0x18, &r18);
    COLD_HS_DIAG[7] = r18 | (uint32_t)dco << 16;
    ispi_phy_hs(ok);
    return ok && ispi_phy_check();
}

// The USB interface block: release the PHY's forced suspend (0x401c0000
// bits 25 and 17) and the 48 MHz select (0x401c0008 bit 11), which the ROM
// loader sets for full speed; the PHY clock is ready two ticks later.
static inline void cold_usbif_hs(void) {
    COLD_HS_DIAG[8] = BES_REG(BES_USBIF);
    COLD_HS_DIAG[9] = BES_REG(BES_USBIF + 8u);
    BES_REG(BES_USBIF) = BES_REG(BES_USBIF) & ~(1u << 25 | 1u << 17);
    BES_REG(BES_USBIF + 8u) = BES_REG(BES_USBIF + 8u) & ~(1u << 11);
    COLD_HS_DIAG[10] = BES_REG(BES_USBIF);
    COLD_HS_DIAG[11] = BES_REG(BES_USBIF + 8u);
    cold_wait(2);
}
#endif
