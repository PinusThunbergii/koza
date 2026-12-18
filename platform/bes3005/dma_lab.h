#ifndef KOZA_DMA_LAB_H
#define KOZA_DMA_LAB_H
// DMA-01/02. T1 loader experiments with exclusive channel zero ownership.
#include <stdint.h>

enum {
    TC_CLEAR = 2,
    ERROR_CLEAR = 4,
    RAW_TC = 5,
    RAW_ERROR = 6,
    ENABLED = 7,
    GLOBAL_CONFIG = 12,
    SOURCE = 64,
    DESTINATION,
    LINK,
    CONTROL,
    CHANNEL_CONFIG,
    WORDS = 48,
};
static volatile uint32_t *const dma = (volatile uint32_t *)0x40130000u;
static const uint32_t copy_mode = 0x8c480000u;
static const uint32_t guard = 0x13579bdfu;

static inline void barrier(void) {
#ifdef KOZA_USB_HOST_TEST
    __asm volatile("" ::: "memory");
#else
    __asm volatile("dsb" ::: "memory");
#endif
}

static inline int idle_with_count(uint32_t residual) {
    return dma[GLOBAL_CONFIG] == 0xff1u && dma[ENABLED] == 0xc0u && !dma[RAW_TC] &&
           !dma[RAW_ERROR] && !dma[SOURCE] && !dma[DESTINATION] && !dma[LINK] &&
           dma[CONTROL] == residual && !dma[CHANNEL_CONFIG] && !dma[0x210 / 4];
}

static inline int idle(void) {
    return idle_with_count(0);
}

#endif
