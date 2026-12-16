// Fixed RAM-only DMA test. The CPU owns sample buffers only while stopped.
#include "dma_lab.h"
#include "timer0.h"

enum {
    REPORT = 0x20006700,
    NODE_A = 0x20006740,
    NODE_B = 0x20006760,
    SRC_A = 0x20006800,
    SRC_B = 0x20006900,
    DST_A = 0x20006a00,
    DST_B = 0x20006b00,
    POLL_LIMIT = 100000,
    TRANSITIONS = 64
};
struct node {
    uint32_t source, destination, next, control;
};
_Static_assert(sizeof(struct node) == 16, "Four-word descriptor");
_Static_assert((WORDS + 2) * 4 <= 256, "Guarded samples must fit each slot");
static volatile struct node *const a = (volatile struct node *)NODE_A;
static volatile struct node *const b = (volatile struct node *)NODE_B;
static volatile uint32_t *const report = (volatile uint32_t *)REPORT;

static uint32_t pattern(uint32_t slot, uint32_t i) {
    uint32_t seq = slot * WORDS + i;
    return (seq << 16) | (0xffffu - seq);
}

static int buffers(int initialize) {
    for (uint32_t slot = 0; slot < 2; slot++) {
        volatile uint32_t *src = (volatile uint32_t *)(SRC_A + slot * 256u);
        volatile uint32_t *dst = (volatile uint32_t *)(DST_A + slot * 256u);
        for (uint32_t i = 0; i < WORDS + 2u; i++) {
            uint32_t sample = pattern(slot, i);
            if (initialize) {
                src[i] = sample;
                dst[i] = guard;
            } else if (src[i] != sample || dst[i] != ((i == 0 || i > WORDS) ? guard : sample)) {
                return 0;
            }
        }
    }
    return 1;
}

static int completed(void) {
    return dma[RAW_TC] == 1 && !dma[RAW_ERROR] && dma[ENABLED] == 0xc0 && !dma[CHANNEL_CONFIG] &&
           !dma[LINK] && dma[CONTROL] == copy_mode && dma[SOURCE] == SRC_B + 4 * WORDS &&
           dma[DESTINATION] == DST_B + 4 * WORDS;
}

static uint32_t transfer(void) {
    dma[SOURCE] = a->source;
    dma[DESTINATION] = a->destination;
    dma[LINK] = a->next;
    dma[CONTROL] = a->control;
    barrier();
    uint32_t mode = dma[CONTROL];
    if (dma[SOURCE] != SRC_A + 4 || dma[DESTINATION] != DST_A + 4 || dma[LINK] != NODE_B ||
        dma[CHANNEL_CONFIG] || (mode != copy_mode && mode != (copy_mode | WORDS)))
        return 2;
    uint32_t start = timer0_sample();
    uint32_t result = 0;
    dma[CHANNEL_CONFIG] = 1;
    barrier();
#ifdef KOZA_DMA_RING
    uint32_t previous = NODE_B, changes = 0, flags = 0;
    for (uint32_t i = 0; i < POLL_LIMIT && changes < TRANSITIONS; ++i) {
        uint32_t link = dma[LINK];
        if ((link != NODE_A && link != NODE_B) || dma[RAW_ERROR])
            break;
        if (link != previous) {
            previous = link;
            ++changes;
        }
        if (dma[RAW_TC] & 1u) {
            dma[TC_CLEAR] = 1;
            ++flags;
        }
    }
    // One aligned store. A prefetched B may execute one more trip through A.
    b->next = 0;
    barrier();
    report[0] = changes;
    report[1] = flags;
    if (changes != TRANSITIONS || !flags)
        result = 3;
#endif
    for (uint32_t i = 0; i < POLL_LIMIT; ++i) {
        if (!(dma[ENABLED] & 1u) || dma[RAW_ERROR])
            break;
    }
    barrier();
    report[2] = start - timer0_sample();
    report[3] = dma[ENABLED];
    report[4] = dma[RAW_TC];
    report[5] = dma[RAW_ERROR];
    for (uint32_t i = 0; i < 5; ++i)
        report[6 + i] = dma[SOURCE + i];
    return completed() ? result : 4;
}

uint32_t koza_dma_pair(void);
__attribute__((section(".entry"))) uint32_t koza_dma_pair(void) {
    if (!idle() || *(volatile const uint32_t *)0x40300000u ||
        *(volatile const uint32_t *)0x400000a4u != 0x202u)
        return 1;
    (void)buffers(1);
    *a = (struct node){SRC_A + 4, DST_A + 4, NODE_B, copy_mode | WORDS};
    *b = (struct node){SRC_B + 4, DST_B + 4, 0, copy_mode | WORDS};
#ifdef KOZA_DMA_RING
    b->next = NODE_A;
#endif
    barrier();
    uint32_t result = transfer();
    dma[CHANNEL_CONFIG] = 0;
    barrier();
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
    barrier();
    if (!idle())
        return 6;
    if (result)
        return result;
    if (!buffers(0))
        return 7;
    volatile uint32_t *const marker = (volatile uint32_t *)(DST_A + 4);
    *marker = 0xfeedfaceu;
    barrier();
    uint32_t start = timer0_sample();
    for (uint32_t i = 0; i < POLL_LIMIT && start - timer0_sample() < 16u; ++i) {
    }
    report[11] = start - timer0_sample();
    if (report[11] < 16u || *marker != 0xfeedfaceu || !idle())
        return 8;
    return 0x4b504149u;
}
