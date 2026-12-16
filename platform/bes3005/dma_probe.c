// DMA-02. Fixed T1 loader experiment only. No peripheral requests or audio output.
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
    SOURCE_BASE = 0x20006400,
    DEST_BASE = 0x20006600,
};
static volatile uint32_t *const dma = (volatile uint32_t *)0x40130000u;
static const uint32_t copy_mode = 0x8c480000u;
static const uint32_t guard = 0x13579bdfu;

static void barrier(void) {
    __asm volatile("dsb" ::: "memory");
}

static int idle(void) {
    return dma[GLOBAL_CONFIG] == 0xff1u && dma[ENABLED] == 0xc0u && !dma[RAW_TC] &&
           !dma[RAW_ERROR] && !dma[SOURCE] && !dma[DESTINATION] && !dma[LINK] && !dma[CONTROL] &&
           !dma[CHANNEL_CONFIG] && !dma[0x210 / 4];
}

static uint32_t frame(uint32_t n) {
    return (n << 16) | (0xffffu - n);
}

uint32_t koza_dma_probe(void);

__attribute__((section(".entry"))) uint32_t koza_dma_probe(void) {
    if (!idle() || *(volatile const uint32_t *)0x40300000u ||
        *(volatile const uint32_t *)0x400000a4u != 0x202u)
        return 1;
    volatile uint32_t *const src = (volatile uint32_t *)SOURCE_BASE;
    volatile uint32_t *const dst = (volatile uint32_t *)DEST_BASE;
    for (uint32_t i = 0; i < WORDS + 2u; ++i) {
        src[i] = frame(i);
        dst[i] = guard;
    }
    dma[SOURCE] = SOURCE_BASE + 4u;
    dma[DESTINATION] = DEST_BASE + 4u;
    dma[CONTROL] = copy_mode | WORDS;
    barrier();
    uint32_t armed = dma[CONTROL];
    uint32_t result = 2;
    if (dma[SOURCE] == SOURCE_BASE + 4u && dma[DESTINATION] == DEST_BASE + 4u && !dma[LINK] &&
        !dma[CHANNEL_CONFIG] && (armed == copy_mode || armed == (copy_mode | WORDS))) {
        dma[CHANNEL_CONFIG] = 1;
        barrier();
        for (uint32_t i = 0; i < 100000u; ++i) {
            if ((dma[RAW_TC] | dma[RAW_ERROR]) & 1u)
                break;
        }
        barrier();
        result = 3;
        if (dma[RAW_TC] == 1 && !dma[RAW_ERROR] && dma[SOURCE] == SOURCE_BASE + 4u * WORDS &&
            dma[DESTINATION] == DEST_BASE + 4u * WORDS && dma[CONTROL] == copy_mode)
            result = 0;
    }
    dma[CHANNEL_CONFIG] = 0;
    barrier();
    if ((dma[ENABLED] & 1u) || dma[CHANNEL_CONFIG])
        return 4;
    if (dma[RAW_TC] & 1u)
        dma[TC_CLEAR] = 1;
    if (dma[RAW_ERROR] & 1u)
        dma[ERROR_CLEAR] = 1;
    dma[CONTROL] = 0;
    dma[DESTINATION] = 0;
    dma[SOURCE] = 0;
    barrier();
    if (!idle())
        return 5;
    if (result)
        return result;
    for (uint32_t i = 0; i < WORDS + 2u; ++i) {
        uint32_t expected = (i == 0 || i == WORDS + 1u) ? guard : frame(i);
        if (src[i] != frame(i) || dst[i] != expected)
            return 6;
    }
    // Low byte reports the pre-enable count readback.
    return 0x4b444d00u | (armed & 0xffu);
}
