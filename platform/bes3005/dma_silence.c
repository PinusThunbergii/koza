// T1 RAM fixture. AUDIO-05/06 and DMA-07. No analog output channels.
#include "dma_lab.h"
#include "timer0.h"
#include "tx_rate.h"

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
    EMPTY = 16,
    PREFILL = 20,
    OFF = 0x150200,
    RUN = 0x150201,
    ZERO = 0x20006800,
    NODES = 0x20006810,
    FIFO = 0x4030001c,
    BLOCKS = 64,
#ifdef KOZA_DMA_TUNE
    TRANSFERS = 3072,
    MAX_TICKS = 48000,
    REPORT = 0x20006780,
    RATE_CFG = 57,
    PHASE = 58,
    RX_PHASE = 59,
#else
#ifdef KOZA_DMA_LATE
    TRANSFERS = 96,
#else
    TRANSFERS = 1536,
#endif
    MAX_TICKS = 32000,
    REPORT = 0x20006700,
#endif
    REQUEST = 0x841,
};
struct node {
    uint32_t src, dst, next, control;
};
_Static_assert(sizeof(struct node) == 16, "Four words per descriptor");
_Static_assert(NODES + (BLOCKS - 1) * sizeof(struct node) <= 0x20006c00, "Fixture limit");
static volatile struct node *const nodes = (volatile struct node *)NODES;
static volatile uint32_t *const zero = (volatile uint32_t *)ZERO;
static volatile uint32_t *const digital = (volatile uint32_t *)0x40300000;
static volatile uint32_t *const report = (volatile uint32_t *)REPORT;
static const uint32_t control = 0x80480000u | TRANSFERS;

static void settle(void) {
    barrier();
    for (unsigned i = 0; i < 500; i++)
        __asm volatile("nop");
}

static int baseline(void) {
#ifdef KOZA_DMA_TUNE
    if (digital[RATE_CFG] || digital[PHASE] || digital[RX_PHASE])
        return 0;
#endif
    return idle() && !digital[IFACE] && !digital[FLUSH] && digital[THRESHOLD] == 0x44 &&
           !digital[RX] && digital[TX] == EMPTY && digital[MODE] == 1 && !digital[SYNC] &&
           !digital[CLOCK] && digital[RESET] == 63 && digital[ADC] == 0x87c &&
           digital[ENGINE] == OFF && *(const volatile uint32_t *)0x400000a4 == 0x202 &&
           *(const volatile uint32_t *)0x400000ac == 0x0a418820;
}

// Block zero lives in the channel registers. The last SRAM node terminates the chain.
static uint32_t link_after(unsigned block) {
    return block + 1u < BLOCKS ? NODES + 16u * block : 0;
}

static int prepare(void) {
    *zero = 0;
    for (unsigned i = 1; i < BLOCKS; i++)
        nodes[i - 1] = (struct node){ZERO, FIFO, link_after(i), control};
    barrier();
    for (unsigned i = 1; i < BLOCKS; i++) {
        volatile struct node *p = &nodes[i - 1];
        if (p->src != ZERO || p->dst != FIFO || p->next != link_after(i) || p->control != control)
            return 0;
    }
    dma[SOURCE] = ZERO;
    dma[DESTINATION] = FIFO;
    dma[LINK] = NODES;
    dma[CONTROL] = control;
    barrier();
    uint32_t value = dma[CONTROL];
    return !*zero && dma[SOURCE] == ZERO && dma[DESTINATION] == FIFO && dma[LINK] == NODES &&
           !dma[CHANNEL_CONFIG] && (value == control || value == 0x80480000u);
}

#if defined(KOZA_DMA_SOF) || defined(KOZA_DMA_TUNE)
// USB-03. Read DSTS only. The resident loader owns the USB controller.
static uint32_t frame(void) {
    return (*(const volatile uint32_t *)0x40180808u >> 8) & 0x3fffu;
}

#endif

#ifdef KOZA_DMA_TUNE
static int apply_factor(uint32_t factor, unsigned slot) {
    if (!factor)
        return 0;
    digital[RATE_CFG] = 7;
    settle();
    digital[PHASE] = factor;
    settle();
    digital[RATE_CFG] = 15;
    settle();
    report[slot] = digital[PHASE];
    return report[slot] == factor && digital[RATE_CFG] == 15;
}

// Two disjoint one-second windows. Ignore ten frames after the phase update.
static int observe(unsigned changes, unsigned done, uint32_t elapsed) {
#ifdef KOZA_DMA_TRACK
    int adjust = changes > 1011 && changes < 2011 && (changes - 1011u) % 50u == 0;
#else
    const int adjust = 0;
#endif
    if (!adjust && changes != 1 && changes != 1001 && changes != 1011 && changes != 2011)
        return 1;
    uint32_t remaining = dma[CONTROL] & 0xfffu;
    uint32_t queued = digital[TX] - EMPTY;
    if (!remaining || remaining > TRANSFERS || queued > 4 || dma[LINK] != link_after(done) ||
        dma[RAW_TC])
        return 0;
    uint32_t consumed = (done + 1u) * TRANSFERS - remaining - queued;
#ifdef KOZA_DMA_TRACK
    if (adjust) {
        uint32_t actual = consumed - report[21];
#ifdef KOZA_TX_44100
        uint32_t target = ((changes - 1011u) / 50u) * TX_INTERVAL_WORDS;
#else
        uint32_t target = (changes - 1011u) * 96u;
#endif
        uint32_t error = actual > target ? actual - target : target - actual;
        if (error > report[25])
            report[25] = error;
        report[26]++;
        return apply_factor(tx_track_q30(report[24], actual, target), 27);
    }
#endif
    unsigned slot = changes == 1 ? 16 : changes == 1001 ? 18 : changes == 1011 ? 20 : 22;
    report[slot] = elapsed;
    report[slot + 1] = consumed;
    if (changes == 1001) {
        uint32_t factor = tx_rate_q30(consumed - report[17]);
        return apply_factor(factor, 24);
    }
    return 1;
}
#elif defined(KOZA_DMA_SOF)
// Boundaries must fall inside a block. Reject a completion racing the snapshot.
static void snapshot(unsigned offset, unsigned done, uint32_t elapsed) {
    report[offset] = elapsed;
    report[offset + 1] = done;
    report[offset + 2] = dma[CONTROL];
    report[offset + 3] = digital[TX];
    report[offset + 4] = dma[RAW_TC] | (dma[LINK] != link_after(done) ? 2u : 0u);
}
#endif

#ifdef KOZA_DMA_LATE
// Deliberately miss polls while DMA continues with immutable zeros.
// A forward link is unambiguous only inside this finite chain.
static int catch_up(unsigned *done, uint32_t link) {
    if (*done != 9 && *done != 33)
        return 0;
    unsigned slot = *done == 9 ? 16 : 18;
    unsigned first = *done;
    while (*done < BLOCKS - 1 && link_after(*done) != link)
        ++*done;
    if (*done >= BLOCKS - 1 || *done == first)
        return 0;
    report[slot] = *done;
    report[slot + 1] = link;
    report[15] += *done - first;
    return 1;
}

static int delay_polls(unsigned done) {
    if (done != 8 && done != 32)
        return 1;
    uint32_t ticks = done == 8 ? 56u : 88u;
    uint32_t start = timer0_sample();
    for (unsigned i = 0; i < 500000 && start - timer0_sample() < ticks; i++) {
    }
    return start - timer0_sample() >= ticks;
}
#endif

static uint32_t stream(void) {
#ifdef KOZA_DMA_TUNE
    digital[PHASE] = 0x40000000;
    settle();
    digital[RATE_CFG] = 14;
    settle();
#endif
    if (!prepare())
        return 2;
    dma[CHANNEL_CONFIG] = REQUEST;
    settle();
    if (digital[TX] != EMPTY || dma[ENABLED] != 0xc1 || dma[RAW_TC] || dma[RAW_ERROR])
        return 3;
    digital[IFACE] = 0x21;
    settle();
    report[0] = digital[TX];
    report[1] = dma[CONTROL];
    if (report[0] != PREFILL || report[1] != control - 4u || dma[RAW_TC] || dma[RAW_ERROR])
        return 4;
#ifdef KOZA_DMA_TUNE
    digital[RATE_CFG] = 15;
    settle();
#endif
    digital[ENGINE] = RUN;
    settle();
    if (digital[ENGINE] != RUN || digital[TX] != PREFILL)
        return 5;
#ifdef KOZA_DMA_TUNE
    uint32_t last = frame(), changes = 0;
#elif defined(KOZA_DMA_SOF)
    uint32_t last = frame(), changes = 0, stride = 0;
#endif
    uint32_t start = timer0_sample();
    digital[IFACE] = 0x29;
    unsigned done = 0;
    uint32_t previous = 0, minimum = MAX_TICKS, maximum = 0, low = PREFILL;
    for (unsigned poll = 0; poll < 8000000u && done < BLOCKS; poll++) {
        uint32_t level = digital[TX];
        if (level < low)
            low = level;
        uint32_t elapsed = start - timer0_sample();
        if (elapsed >= MAX_TICKS || dma[RAW_ERROR])
            return 6;
#ifdef KOZA_DMA_TUNE
        uint32_t current = frame();
        if (current != last && changes < 2011) {
            if (((current - last) & 0x7ffu) != 1 || !observe(++changes, done, elapsed))
                return 14;
            last = current;
        }
#elif defined(KOZA_DMA_SOF)
        uint32_t current = frame();
        if (current != last && changes < 1001) {
            uint32_t step = (current - last) & 0x7ffu;
            if (changes == 1)
                stride = step;
            if (changes > 1 && step != stride)
                report[19]++;
            last = current;
            changes++;
            if (changes == 1 || changes == 1001) {
                unsigned offset = changes == 1 ? 20 : 25;
                snapshot(offset, done, elapsed);
                report[changes == 1 ? 17 : 18] = current;
            }
        }
#endif
        if (!(dma[RAW_TC] & 1u))
            continue;
        uint32_t delta = elapsed - previous;
        previous = elapsed;
        if (delta < minimum)
            minimum = delta;
        if (delta > maximum)
            maximum = delta;
        done++;
        report[2] = done;
        report[3] = elapsed;
        report[4] = minimum;
        report[5] = maximum;
        report[6] = low;
        report[7] = dma[LINK];
#ifdef KOZA_DMA_LATE
        report[14]++;
        if (report[7] != link_after(done) && !catch_up(&done, report[7]))
            return 7;
#else
        if (report[7] != link_after(done))
            return 7;
#endif
        dma[TC_CLEAR] = 1;
        barrier();
#ifdef KOZA_DMA_LATE
        if (!delay_polls(done))
            return 16;
#endif
    }
#ifdef KOZA_DMA_TUNE
    report[15] = changes;
    if (changes != 2011)
        return 15;
#elif defined(KOZA_DMA_SOF)
    report[15] = stride;
    report[16] = changes;
#endif
    report[8] = digital[TX];
    report[9] = dma[ENABLED];
    report[10] = dma[RAW_ERROR];
    if (done != BLOCKS || report[9] != 0xc0 || report[10] || dma[CHANNEL_CONFIG] != 0x840 ||
        dma[SOURCE] != ZERO || dma[DESTINATION] != FIFO || *zero)
        return 8;
    uint32_t then = timer0_sample();
    for (unsigned i = 0; i < 100000 && then - timer0_sample() < 32u; i++) {
    }
    report[11] = digital[TX];
    report[12] = then - timer0_sample();
    if (report[11] != EMPTY || report[12] < 32u)
        return 9;
    return low > EMPTY && minimum > 0 ? 0u : 10u;
}

uint32_t koza_dma_silence(void);
__attribute__((section(".entry"))) uint32_t koza_dma_silence(void) {
    if (!baseline())
        return 1;
    uint32_t rc = stream();
    digital[IFACE] = 0;
    settle();
    dma[CHANNEL_CONFIG] = 0;
    settle();
    digital[ENGINE] = OFF;
    settle();
#ifdef KOZA_DMA_TUNE
    digital[RATE_CFG] = 0;
    settle();
    digital[PHASE] = 0;
    settle();
#endif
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
        report[13] = 1;
        digital[FLUSH] = 2;
        settle();
        digital[FLUSH] = 0;
        settle();
        if (!rc)
            rc = 12;
    }
    if (!baseline())
        return 13;
    return rc ? rc : 0x4b53494cu;
}
