// DMA-10. Digital transport only, with no analog channels selected.
#include "dma_lab.h"
#include "timer0.h"
#include "pcm.h"

enum {
    IFACE = 0,
    FLUSH = 1,
    THRESHOLD = 2,
    RX = 5,
    TX = 6,
    MODE = 12,
    SYNC = 15,
    CLOCK = 16,
    RESET = 18,
    ADC = 32,
    ENGINE = 35,
    RATE_CFG = 57,
    EMPTY = 16,
    PREFILL = 20,
    OFF = 0x150200,
    RUN = 0x150201,
    REPORT = 0x200066e0,
    QUEUE = 0x20006720,
    NODES = 0x20006980,
    FIFO = 0x4030001c,
#ifdef KOZA_DMA_BURST
    SLOTS = 0x20007170,
    BLOCKS = 128,
    LIMIT = 0x20007300,
#else
    SLOTS = 0x20006a70,
    BLOCKS = 16,
    LIMIT = 0x20006c00,
    SHORT_BLOCK = 8,
#endif
    FRAMES = 6,
    REQUEST = 0x841
};
struct node {
    uint32_t source, destination, next, control;
};
struct slot {
    uint32_t before;
    struct stereo data[PCM_BLOCK];
    uint32_t after;
};
_Static_assert(sizeof(struct pcm) <= NODES - QUEUE, "queue bounds");
_Static_assert(sizeof(struct node) == 16 && NODES + (BLOCKS - 1) * 16 <= SLOTS, "chain bounds");
_Static_assert(sizeof(struct slot) == 200 && SLOTS + 2 * sizeof(struct slot) <= LIMIT,
               "sample bounds");
_Static_assert(PCM_BLOCK == 48 && sizeof(struct stereo) == 4, "PCM16 stereo");

static struct pcm *const queue = (struct pcm *)QUEUE;
static volatile struct node *const nodes = (volatile struct node *)NODES;
static struct slot *const slots = (struct slot *)SLOTS;
static volatile uint32_t *const report = (volatile uint32_t *)REPORT;
static volatile uint32_t *const digital = (volatile uint32_t *)0x40300000;
static const uint32_t control = 0x84240060u;

static void settle(void) {
    barrier();
    for (unsigned i = 0; i < 500; i++)
        __asm volatile("nop");
}

static int baseline(void) {
    return idle() && !digital[IFACE] && !digital[FLUSH] && digital[THRESHOLD] == 0x44 &&
           !digital[RX] && digital[TX] == EMPTY && digital[MODE] == 1 && !digital[SYNC] &&
           !digital[CLOCK] && digital[RESET] == 63 && digital[ADC] == 0x87c &&
           digital[ENGINE] == OFF && !digital[RATE_CFG] &&
           *(const volatile uint32_t *)0x400000a4 == 0x202 &&
           *(const volatile uint32_t *)0x400000ac == 0x0a418820;
}

static uint32_t source(unsigned block) {
    return (uint32_t)(uintptr_t)slots[block & 1u].data;
}
static uint32_t link_after(unsigned block) {
    return block + 1u < BLOCKS ? NODES + 16u * block : 0;
}

#ifdef KOZA_DMA_BURST
// A 1 kHz period at nominal 48 kHz, peak 128 PCM16 units.
// The first and last eight periods are silent. Ramp by one step per period.
static int render(unsigned block) {
    static const int16_t wave[24] = {0,   17,  33,  49,  64,  78,  91, 102, 111, 118, 124, 127,
                                     128, 127, 124, 118, 111, 102, 91, 78,  64,  49,  33,  17};
    unsigned edge = block < BLOCKS / 2 ? block : BLOCKS - 1u - block;
    int scale = edge < 8 ? 0 : edge >= 24 ? 16 : (int)edge - 7;
    struct slot *s = &slots[block & 1u];
    if (s->before != guard || s->after != guard)
        return 0;
    for (unsigned i = 0; i < 24; i++) {
        int16_t value = (int16_t)(wave[i] * scale / 16);
        s->data[i] = (struct stereo){value, 0};
        s->data[i + 24] = (struct stereo){(int16_t)-value, 0};
    }
    barrier();
    report[0]++;
    report[1] += PCM_BLOCK;
    return s->before == guard && s->after == guard;
}
#else
static int render(unsigned block) {
    static const uint8_t silence[FRAMES * 4] = {0};
    unsigned frames = block == SHORT_BLOCK ? PCM_BLOCK - FRAMES : PCM_BLOCK;
    for (unsigned i = 0; i < frames; i += FRAMES)
        if (!pcm_receive(queue, silence, sizeof silence))
            return 0;
    struct slot *s = &slots[block & 1u];
    if (pcm_render(queue, s->data) != frames || queue->playback.count)
        return 0;
    barrier();
    for (unsigned i = 0; i < PCM_BLOCK; i++)
        if (s->data[i].left || s->data[i].right)
            return 0;
    report[0]++;
    report[1] += frames;
    return s->before == guard && s->after == guard;
}

#endif

static int prepare(void) {
    // The loader fixture clears the entire data area before entry.
    if (queue->playback.head || queue->playback.count || queue->playback.silent ||
        queue->playback.dropped)
        return 0;
    for (unsigned i = 0; i < 2; i++) {
        slots[i].before = guard;
        slots[i].after = guard;
        if (!render(i))
            return 0;
    }
    for (unsigned i = 1; i < BLOCKS; i++)
        nodes[i - 1] = (struct node){source(i), FIFO, link_after(i), control};
    barrier();
    for (unsigned i = 1; i < BLOCKS; i++) {
        volatile struct node *p = &nodes[i - 1];
        if (p->source != source(i) || p->destination != FIFO || p->next != link_after(i) ||
            p->control != control)
            return 0;
    }
    digital[MODE] = 5;
    dma[SOURCE] = source(0);
    dma[DESTINATION] = FIFO;
    dma[LINK] = NODES;
    dma[CONTROL] = control;
    barrier();
    uint32_t value = dma[CONTROL];
    return digital[MODE] == 5 && dma[SOURCE] == source(0) && dma[DESTINATION] == FIFO &&
           dma[LINK] == NODES && !dma[CHANNEL_CONFIG] && (value == control || value == 0x84240000u);
}

static int active(unsigned block) {
    uint32_t pos = dma[SOURCE] - source(block);
    return pos < 192 && dma[LINK] == link_after(block) && !(dma[RAW_TC] | dma[RAW_ERROR]);
}

static uint32_t play(void) {
    if (!prepare())
        return 2;
    dma[CHANNEL_CONFIG] = REQUEST;
    settle();
    if (dma[ENABLED] != 0xc1 || digital[TX] != EMPTY || !active(0))
        return 3;
    digital[IFACE] = 0x21;
    settle();
    if (digital[TX] != PREFILL || dma[CONTROL] != control - 4u || !active(0))
        return 4;
    digital[ENGINE] = RUN;
    settle();
    if (digital[ENGINE] != RUN)
        return 5;
    uint32_t start = timer0_sample();
    digital[IFACE] = 0x29;
    unsigned done = 0;
    for (unsigned poll = 0; poll < 500000u * (BLOCKS / 16u) && done < BLOCKS; poll++) {
        if (dma[RAW_ERROR] || start - timer0_sample() > 32u * BLOCKS || digital[TX] <= EMPTY)
            return 6;
        if (!(dma[RAW_TC] & 1u))
            continue;
        done++;
        report[2] = done;
        if (dma[LINK] != link_after(done))
            return 7;
        dma[TC_CLEAR] = 1;
        barrier();
        if (done + 1u < BLOCKS) {
            uint32_t then = timer0_sample();
            if (!active(done) || !render(done + 1u) || !active(done))
                return 8;
            uint32_t cost = then - timer0_sample();
            if (cost > report[3])
                report[3] = cost;
        }
    }
    report[4] = start - timer0_sample();
    report[5] = dma[SOURCE];
    report[6] = queue->playback.silent;
    report[7] = queue->playback.dropped;
    if (done != BLOCKS || dma[ENABLED] != 0xc0 || dma[RAW_ERROR] || dma[CHANNEL_CONFIG] != 0x840 ||
        report[5] != source(BLOCKS - 1) + 190 || report[6] != (BLOCKS == 16 ? FRAMES : 0) ||
        report[7])
        return 9;
    uint32_t then = timer0_sample();
    for (unsigned i = 0; i < 100000 && then - timer0_sample() < 32; i++) {
    }
    report[8] = digital[TX];
    return report[8] == EMPTY && then - timer0_sample() >= 32 ? 0u : 10u;
}

uint32_t koza_dma_pcm(void);
__attribute__((section(".entry"))) uint32_t koza_dma_pcm(void) {
    if (!baseline())
        return 1;
#ifdef KOZA_DMA_BURST
    if (digital[36] || digital[37] || digital[38])
        return 1;
#endif
    uint32_t rc = play();
    digital[IFACE] = 0;
    settle();
    dma[CHANNEL_CONFIG] = 0;
    settle();
    digital[ENGINE] = OFF;
    settle();
    digital[MODE] = 1;
    settle();
    if ((dma[ENABLED] & 1u) || dma[CHANNEL_CONFIG])
        return 11;
    if (dma[RAW_TC] & 1u)
        dma[TC_CLEAR] = 1;
    if (dma[RAW_ERROR] & 1u)
        dma[ERROR_CLEAR] = 1;
    dma[LINK] = 0;
    dma[CONTROL] = 0;
    dma[SOURCE] = 0;
    dma[DESTINATION] = 0;
    if (digital[TX] != EMPTY) {
        digital[FLUSH] = 2;
        settle();
        digital[FLUSH] = 0;
        settle();
        if (!rc)
            rc = 12;
    }
    if (!baseline())
        return 13;
#ifdef KOZA_DMA_BURST
    if (digital[36] || digital[37] || digital[38])
        return 14;
    return rc ? rc : 0x4b425253u;
#else
    return rc ? rc : 0x4b50434du;
#endif
}
