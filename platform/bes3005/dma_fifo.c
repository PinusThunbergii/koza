// AUDIO-03 and DMA-05. Three zero words only. No DAC, ADC, gain or PMU writes.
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
    ZERO_B = 0x20006900,
    SECOND = 0x20006760,
    FIFO = 0x4030001c,
    REQUEST = 0x841,
    EMPTY = 0x10
};
static volatile uint32_t *const digital = (volatile uint32_t *)0x40300000u;
static volatile uint32_t *const report = (volatile uint32_t *)0x20006700u;
static volatile uint32_t *const second = (volatile uint32_t *)SECOND;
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

static uint32_t send_pair(void) {
    *(volatile uint32_t *)ZERO_A = 0;
    *(volatile uint32_t *)ZERO_B = 0;
    second[0] = ZERO_B;
    second[1] = FIFO;
    second[2] = 0;
    second[3] = fixed_mode | 2u;
    dma[SOURCE] = ZERO_A;
    dma[DESTINATION] = FIFO;
    dma[LINK] = SECOND;
    dma[CONTROL] = fixed_mode | 1u;
    barrier();
    uint32_t mode = dma[CONTROL];
    if (dma[SOURCE] != ZERO_A || dma[DESTINATION] != FIFO || dma[LINK] != SECOND ||
        dma[CHANNEL_CONFIG] || (mode != fixed_mode && mode != (fixed_mode | 1u)) ||
        second[0] != ZERO_B || second[1] != FIFO || second[2] || second[3] != (fixed_mode | 2u) ||
        *(volatile uint32_t *)ZERO_A || *(volatile uint32_t *)ZERO_B)
        return 2;
    dma[CHANNEL_CONFIG] = REQUEST;
    settle();
    report[0] = digital[TX];
    report[1] = dma[ENABLED];
    report[2] = dma[RAW_TC];
    if (report[0] != EMPTY || report[1] != 0xc1 || report[2] || dma[RAW_ERROR])
        return 3;
    digital[INTERFACE] = 0x21;
    settle();
    // A completion flag alone may refer to the first block.
    for (unsigned i = 0; i < 100000u; ++i) {
        if (!(dma[ENABLED] & 1u) || dma[RAW_ERROR])
            break;
    }
    barrier();
    report[3] = digital[TX];
    report[4] = dma[ENABLED];
    report[5] = dma[RAW_TC];
    report[6] = dma[RAW_ERROR];
    report[7] = dma[SOURCE];
    report[8] = dma[DESTINATION];
    report[9] = dma[LINK];
    report[10] = dma[CHANNEL_CONFIG];
    return report[3] == EMPTY + 3 && report[4] == 0xc0 && report[5] == 1 && !report[6] &&
                   report[7] == ZERO_B && report[8] == FIFO && !report[9] &&
                   report[10] == (REQUEST & ~1u)
               ? 0u
               : 4u;
}

uint32_t koza_dma_fifo(void);
__attribute__((section(".entry"))) uint32_t koza_dma_fifo(void) {
    if (!baseline())
        return 1;
    uint32_t rc = send_pair();
    digital[INTERFACE] = 0;
    dma[CHANNEL_CONFIG] = 0;
    settle();
    if ((dma[ENABLED] & 1u) || dma[CHANNEL_CONFIG])
        return 5;
    if (dma[RAW_TC] & 1u)
        dma[TC_CLEAR] = 1;
    if (dma[RAW_ERROR] & 1u)
        dma[ERROR_CLEAR] = 1;
    dma[LINK] = 0;
    dma[CONTROL] = 0;
    dma[DESTINATION] = 0;
    dma[SOURCE] = 0;
    digital[FLUSH] = 2;
    settle();
    digital[FLUSH] = 0;
    settle();
    report[11] = digital[TX];
    if (!baseline())
        return 6;
    return rc ? rc : 0x4b465458u;
}
