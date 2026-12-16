// AUDIO-04. Fixed zero DMA with explicit FIFO discard.
#include "timer0.h"
#include "dma_lab.h"

enum {
    INTERFACE = 0,
    FLUSH = 1,
    THRESHOLD = 2,
    RX = 5,
    TX = 6,
    RESET_STATE = 18,
    DAC_STATE = 35,
    ZERO_A = 0x20006800,
    FIFO = 0x4030001c,
    REQUEST = 0x841,
    EMPTY = 0x10
};
static volatile uint32_t *const digital = (volatile uint32_t *)0x40300000u;
static volatile uint32_t *const report = (volatile uint32_t *)0x20006700u;
static const uint32_t fixed_mode = 0x80480000u;

static void settle(void) {
    barrier();
    for (unsigned i = 0; i < 500; ++i)
        __asm volatile("nop");
}

static int baseline(void) {
    return idle() && !digital[INTERFACE] && !digital[FLUSH] && digital[THRESHOLD] == 0x44 &&
           !digital[RX] && digital[TX] == EMPTY && digital[RESET_STATE] == 0x3f &&
           digital[DAC_STATE] == 0x150200 && *(volatile const uint32_t *)0x400000a4u == 0x202 &&
           *(volatile const uint32_t *)0x400000acu == 0x0a418820u;
}

// AUDIO-04. Stall a single DMA transfer repeatedly. No sample clock required.

static void discard(void) {
    digital[INTERFACE] = 0;
    settle();
    digital[FLUSH] = 2;
    settle();
    digital[FLUSH] = 0;
    settle();
}

static uint32_t transfer(void) {
    const uint32_t control = fixed_mode | 256u;
    *(volatile uint32_t *)ZERO_A = 0;
    dma[SOURCE] = ZERO_A;
    dma[DESTINATION] = FIFO;
    dma[CONTROL] = control;
    barrier();
    uint32_t mode = dma[CONTROL];
    if (dma[SOURCE] != ZERO_A || dma[DESTINATION] != FIFO || dma[LINK] || dma[CHANNEL_CONFIG] ||
        (mode != fixed_mode && mode != control) || *(volatile uint32_t *)ZERO_A)
        return 2;
    dma[CHANNEL_CONFIG] = REQUEST;
    settle();
    uint32_t start = timer0_sample();
    uint32_t total = 0;
    for (unsigned i = 0; i < 63; i++) {
        uint32_t threshold = i == 1 ? 0x24u : i == 2 ? 0x14u : 0x44u;
        uint32_t expected = i == 1 ? 6u : i == 2 ? 7u : i == 62 ? 3u : 4u;
        digital[THRESHOLD] = threshold;
        settle();
        if (digital[THRESHOLD] != threshold || digital[TX] != EMPTY || dma[ENABLED] != 0xc1 ||
            dma[RAW_TC] || dma[RAW_ERROR])
            return 3;
        digital[INTERFACE] = 0x21;
        settle();
        uint32_t initial = digital[TX];
        uint32_t then = timer0_sample();
        for (unsigned poll = 0; poll < 100000 && then - timer0_sample() < 32u; poll++) {
        }
        uint32_t level = digital[TX];
        report[4] = level;
        report[5] = dma[ENABLED];
        report[6] = dma[RAW_TC];
        report[7] = dma[RAW_ERROR];
        if (then - timer0_sample() < 32u || initial != EMPTY + expected || level != initial ||
            report[5] != (i == 62 ? 0xc0u : 0xc1u) || report[6] != (i == 62 ? 1u : 0u) || report[7])
            return 4;
        total += level - EMPTY;
        report[0] = i + 1;
        report[1] = total;
        if (i < 3)
            report[8 + i] = level;
        discard();
    }
    report[2] = start - timer0_sample();
    return total == 256 && dma[SOURCE] == ZERO_A && dma[DESTINATION] == FIFO && !dma[LINK] &&
                   dma[CHANNEL_CONFIG] == (REQUEST & ~1u) && !*(volatile uint32_t *)ZERO_A
               ? 0u
               : 5u;
}

uint32_t koza_dma_pressure(void);
__attribute__((section(".entry"))) uint32_t koza_dma_pressure(void) {
    if (!baseline())
        return 1;
    uint32_t rc = transfer();
    digital[INTERFACE] = 0;
    dma[CHANNEL_CONFIG] = 0;
    settle();
    digital[THRESHOLD] = 0x44;
    if ((dma[ENABLED] & 1u) || dma[CHANNEL_CONFIG])
        return 6;
    if (dma[RAW_TC] & 1u)
        dma[TC_CLEAR] = 1;
    if (dma[RAW_ERROR] & 1u)
        dma[ERROR_CLEAR] = 1;
    dma[CONTROL] = 0;
    dma[DESTINATION] = 0;
    dma[SOURCE] = 0;
    discard();
    report[3] = digital[TX];
    if (!baseline())
        return 7;
    return rc ? rc : 0x4b505258u;
}
