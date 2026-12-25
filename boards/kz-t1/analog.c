#include "analog.h"
#include "../../platform/bes3005/start.h"
#include "dre.h"
#include "../../platform/bes3005/ispi.h"
#include "../../platform/bes3005/regs.h"
#include "../../platform/bes3005/timer0.h"

enum {
    PAGE = 0x60,
    GATE_REG = 0x86,
    GATE_CLOSED = 0x8c00,
    GATE_OPEN = 0x8c10,
    MARK = 0x82, // page 1; bit 15 is owned by the hardware
    BIT15 = 0x8000,
    DCO = 0x66, // page 1; drifts between sessions
    PMU_BIAS = 0x29,
    PMU_LDO = 0x2a,
    SETTLE = 160,
};
static volatile uint32_t *const codec = (volatile uint32_t *)BES_CODEC;

// Page 0 words the loader leaves behind (docs/codec-interface.md section 2).
static const struct {
    uint8_t reg;
    uint16_t value;
} loader[] = {{0x62, 0x10ea}, {0x65, 0x0009}, {0x66, 0x0094}, {0x68, 0x1900},
              {0x69, 0x0100}, {0x86, 0x8c00}, {0x88, 0x078f}, {0x89, 0x8000}};

static unsigned status, page;
static bool powered, mic_on, gate_open, dre_words, dre_on;
static uint16_t base82, dco;
// Start steps attempted, as a bit per step of section 5a step 4.
static unsigned attempted;

static void fail(unsigned code) {
    if (!status)
        status = code;
}

static void wait(uint32_t ticks) {
    const uint32_t start = timer0_sample();
    while (start - timer0_sample() < ticks) {
    }
}

static bool quiet(void) {
    return !codec[BES_CODEC_CONFIG / 4] && codec[BES_CODEC_DAC / 4] == BES_CODEC_DAC_OFF &&
           !codec[BES_CODEC_GAIN0 / 4] && !codec[BES_CODEC_GAIN1 / 4];
}

static bool select_page(unsigned p) {
    uint16_t a, b, c;
    if (!ispi_select(ISPI_ANALOG) || !ispi_write(PAGE, p ? 0xa010 : 0xa000))
        return false;
    page = p;
    if (!p)
        return ispi_read(0x62, &a) && a == 0x10ea && ispi_read(0x69, &b) && b == 0x0100;
    return ispi_read(0x62, &a) && a == 0x70fd && ispi_read(0x65, &b) && b == 0x02a5 &&
           ispi_read(0x68, &c) && c == 0xa600;
}

static bool expect(uint8_t reg, uint16_t value) {
    uint16_t v;
    return ispi_read(reg, &v) && v == value;
}

static bool gate_closed(void) {
    return page == 0 && expect(GATE_REG, GATE_CLOSED);
}

// One write with its page, a wait and a readback. Mark 0x82 keeps bit 15.
static bool step(unsigned p, uint8_t reg, uint16_t value, uint32_t ticks) {
    if (!select_page(p) || !quiet())
        return false;
    if (reg == MARK) {
        uint16_t now;
        if (!ispi_read(MARK, &now))
            return false;
        value = (uint16_t)((value & 0x7fffu) | (now & BIT15));
    } else if (p == 0 && !expect(GATE_REG, GATE_CLOSED)) {
        return false;
    }
    if (!ispi_write(reg, value))
        return false;
    wait(ticks);
    uint16_t v;
    // Bit 15 of the page 1 mark may flip after a full cycle; compare the rest.
    const uint16_t mask = reg == MARK && p == 1 ? 0x7fffu : 0xffffu;
    return ispi_read(reg, &v) && (v & mask) == (value & mask);
}

KOZA_START static bool pmu(bool on) {
    uint16_t bias, ldo;
    const uint16_t want_bias = on ? 0x3154 : 0x0014, want_ldo = on ? 0x0010 : 0x0000;
    for (unsigned attempt = 0; attempt < 2; attempt++) {
        if (ispi_select(ISPI_PMU) && ispi_write(PMU_BIAS, want_bias) && ispi_drain() &&
            ispi_write(PMU_LDO, want_ldo)) {
            wait(16);
            if (ispi_read(PMU_BIAS, &bias) && bias == want_bias && ispi_read(PMU_LDO, &ldo) &&
                ldo == want_ldo)
                return true;
        }
    }
    return false;
}

// The microphone supply before a start: as the stock firmware leaves it
// (0x016e, 0x0164), or as a previous Koza session switched it off (0x0014,
// 0x0000, the stock firmware's own off words); only a stock start brings the
// first pair back, and a reset after a Koza session keeps the second
// (docs/codec-interface.md, PMU 0x29 and 0x2a).
static bool pmu_idle(void) {
    uint16_t bias, ldo;
    if (!ispi_read(PMU_BIAS, &bias) || !ispi_read(PMU_LDO, &ldo))
        return false;
    return (bias == 0x016e && ldo == 0x0164) || (bias == 0x0014 && ldo == 0x0000);
}

KOZA_START static bool loader_state(void) {
    if (!select_page(0))
        return false;
    for (unsigned i = 0; i < sizeof loader / sizeof loader[0]; i++)
        if (!expect(loader[i].reg, loader[i].value))
            return false;
    return expect(0x82, 0);
}

KOZA_START static bool output_start(void) {
    static const struct {
        uint8_t page, reg;
        uint16_t value, ticks;
    } start[] = {{0, 0x68, 0x1d00, 16}, {1, MARK, 0x0001, 16}, {0, 0x65, 0x00f9, 0},
                 {0, 0x66, 0x0094, 0},  {0, 0x89, 0x8000, 0},  {1, MARK, 0x00c1, 16},
                 {0, 0x66, 0x0194, 32}, {0, 0x86, 0x8c00, 0},  {0, 0x62, 0x10ea, 0},
                 {0, 0x88, 0x078f, 16}};
    uint16_t v;
    if (!select_page(1) || !ispi_read(MARK, &v) || (v != 0 && v != BIT15) ||
        !ispi_read(DCO, &dco) || (dco & 0xf001u) != 0x3000u)
        return false;
    base82 = v;
    for (unsigned i = 0; i < sizeof start / sizeof start[0]; i++) {
        attempted |= 1u << i;
        if (!step(start[i].page, start[i].reg, start[i].value, start[i].ticks))
            return false;
    }
    return true;
}

// Section 5e step 2. Each stop write mirrors an attempted start write.
KOZA_START static bool output_stop(void) {
    bool ok = true;
    uint16_t now = 0;
    if (!select_page(1) || !ispi_read(MARK, &now))
        ok = false;
    const uint16_t keep = now & BIT15;
    struct {
        bool due;
        uint8_t page, reg;
        uint16_t value, ticks;
    } stop[] = {{(attempted & 4u) != 0, 0, 0x66, 0x0094, 16},
                {(attempted & 4u) != 0, 0, 0x65, 0x0009, 0},
                {(attempted & 4u) != 0, 0, 0x66, 0x0094, 0},
                {(attempted & 4u) != 0, 0, 0x86, 0x8c00, 0},
                {(attempted & 32u) != 0, 1, MARK, (uint16_t)(keep | 1u), 16},
                {(attempted & 2u) != 0, 1, MARK, keep, 16},
                {attempted != 0, 0, 0x68, 0x1900, 0}};
    for (unsigned i = 0; i < sizeof stop / sizeof stop[0]; i++) {
        if (!stop[i].due)
            continue;
        if (!step(stop[i].page, stop[i].reg, stop[i].value, stop[i].ticks) &&
            !step(stop[i].page, stop[i].reg, stop[i].value, stop[i].ticks))
            ok = false;
    }
    if (attempted == (1u << 10) - 1u) {
        uint16_t mark, d;
        if (!select_page(1) || !ispi_read(MARK, &mark) || (mark & 0x7fffu) || !ispi_read(DCO, &d) ||
            d != dco)
            ok = false;
        wait(SETTLE);
        // Bit 15 flips on every full cycle (29-ispi-full).
        if (!ispi_read(MARK, &mark) || mark != (base82 ^ BIT15))
            ok = false;
    }
    attempted = 0;
    return ok && (loader_state() || loader_state());
}

KOZA_START static bool mic(bool on) {
    if (on) {
        if (!select_page(1) || !expect(0x83, 0x1c00) || !expect(0x73, 0x0c78) ||
            !expect(0x79, 0x00a0) || !ispi_write(0x73, 0x0c79))
            return false;
        mic_on = true;
        wait(16);
        if (!expect(0x73, 0x0c79) || !ispi_write(0x79, 0x08a0) || !expect(0x79, 0x08a0) ||
            !select_page(0) || !gate_closed())
            return false;
        wait(SETTLE);
        return true;
    }
    bool ok = false;
    for (unsigned attempt = 0; attempt < 2 && !ok; attempt++)
        ok = select_page(1) && ispi_write(0x79, 0x00a0) && ispi_write(0x73, 0x0c78) &&
             expect(0x79, 0x00a0) && expect(0x73, 0x0c78) && expect(0x83, 0x1c00) &&
             select_page(0) && gate_closed();
    mic_on = false;
    return ok;
}

// DRE_EN is set across every gate change: without it the change clicks
// (section 5a). While the gate is open it is clear: DRE stepping the analog
// gain on a decaying note was heard as a short burst of hiss, and without it
// the decays were clean (T1, 2026-12-25).
static bool dre(bool on) {
    if (dre_on == on)
        return true;
    if (!t1_dre_enable(on))
        return false;
    dre_on = on;
    return true;
}

bool t1_gate(bool open) {
    if (!powered || open == gate_open)
        return !status && powered;
    // Closing is always attempted, even after a fault; opening never is.
    if (open && status)
        return false;
    // Opening needs this unit's calibration words (section 5a).
    if (open && !(dre_words && dre(true))) {
        fail(40);
        return false;
    }
    if (!open && dre_words && !dre(true))
        fail(41);
    for (unsigned attempt = 0; attempt < 3; attempt++) {
        // Page 0 stays selected while streaming. Change only bit 4.
        if (!ispi_select(ISPI_ANALOG) || page != 0)
            break;
        if (open && !expect(GATE_REG, GATE_CLOSED))
            break;
        if (ispi_write(GATE_REG, open ? GATE_OPEN : GATE_CLOSED) &&
            expect(GATE_REG, open ? GATE_OPEN : GATE_CLOSED)) {
            gate_open = open;
            if (open && !dre(false)) {
                fail(39);
                return false;
            }
            return true;
        }
        if (open)
            break;
    }
    fail(open ? 40 : 41);
    return false;
}

KOZA_START bool t1_analog_begin(bool output) {
    status = 0;
    attempted = 0;
    gate_open = mic_on = dre_words = dre_on = false;
    if (!ispi_begin())
        fail(30);
    else if (!loader_state() || !quiet())
        fail(31);
    else if (!ispi_select(ISPI_PMU) || !pmu_idle())
        fail(32);
    else if ((powered = true, !pmu(true)))
        fail(33);
    else if (output && !t1_dre_unit())
        fail(36); // not the bench unit: the output stays closed
    else if (output && (dre_words = true, !t1_dre_begin()))
        fail(37);
    else if (!output_start())
        fail(34);
    else if (!mic(true))
        fail(35);
    else if (output && (dre_on = true, !t1_dre_enable(true)))
        fail(38);
    return !status;
}

KOZA_START void t1_analog_end(void) {
    if (gate_open && !t1_gate(false))
        fail(41);
    // Section 5b step 8: DRE_EN off once the digital path is quiet.
    if (dre_on && !(quiet() && t1_dre_enable(false)))
        fail(46);
    dre_on = false;
    if (mic_on && !mic(false))
        fail(42);
    if (attempted && !output_stop())
        fail(43);
    // Section 5e step 6: the loader words return only with the path quiet.
    if (dre_words && !(quiet() && t1_dre_end()))
        fail(47);
    dre_words = false;
    if (powered && !pmu(false))
        fail(44);
    powered = false;
    if (!ispi_select(ISPI_PHY) || !ispi_phy_check())
        fail(45);
}

KOZA_START unsigned t1_analog_status(void) {
    return status;
}
