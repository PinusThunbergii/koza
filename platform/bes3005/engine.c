#include "engine.h"
#include "../../core/rx_rate.h"
#include "../../core/tx_rate.h"
#include "memory_map.h"
#include "timer0.h"
#include "usb/capture_pcm.h"

enum {
    // Codec words (offset / 4).
    CONFIG = 0,
    FLUSH = 1,
    THRESHOLD = 2,
    RX_COUNT = 5,
    TX_STATUS = 6,
    MODE = 12,
    SYNC = 15,
    CLOCK = 16,
    RESET = 18,
    ADC = 32,
    ADC0 = 33,
    DAC = 35,
    IIR_CFG = 56,
    IIR_A = 0x3000 / 4, // ADC IIR channel 0 stage memory (codec-interface.md section 8)
    GAIN0 = 36,
    GAIN1 = 37,
    GAIN_UPDATE = 38,
    // 0x90/0x94 bit 20 (SDK GAIN_SEL): a new gain takes effect at a zero
    // crossing of the signal, so volume steps do not click.
    GAIN_SEL = 1u << 20,
    RSPL = 57,
    TX_STEP = 58,
    RX_STEP = 59,
    DAC_OFF = 0x150200,
    ADC_IDLE = 0x87c,
    ADC_ACTIVE = 0x187f,
    IIR_A_ON = 0x800,     // IIR_CFG: IIR_A enable; channel 0 stage count at bit 15
    IIR_ROUTE = 1u << 30, // ADC0_CFG: channel 0 through IIR_A
    IIR_STAGES = 8,
    // DMA words. Channel n registers start at word 64 + 8n.
    DMA_TC = 5,
    DMA_ERROR = 6,
    DMA_ENABLED = 7,
    DMA_TC_CLEAR = 2,
    DMA_ERROR_CLEAR = 4,
    DMA_GLOBAL = 12,
    SRC = 0,
    DST = 1,
    LLI = 2,
    CTRL = 3,
    CFG = 4,
    FIFO = 0x4030001c,
    TERMINAL = 0x80000000u,
    // RX: 32-bit words, destination increment. TX: 16-bit, source increment.
    RX_CTRL = 0x08480000u + CAPTURE_WORDS,
    TX_CTRL = 0x04240000u + 2 * PCM_BLOCK,
    RX_NODES = 8,
    RX_AHEAD = 6,
    TX_NODES = 16,
    TX_AHEAD = 8,
    GUARD = 4, // never relink a node this close to the active one
    QUEUE = 512,
    QUEUE_TARGET = 192,
    TX_PERIOD = 50,
    // RX nodes are CAPTURE_MS long; the drain lets the whole RX chain run out.
    STALL_MS = 20,
    DRAIN_TICKS = 16 * CAPTURE_MS * (RX_AHEAD + 2),
};
_Static_assert(RX_AHEAD + 1 < RX_NODES && TX_AHEAD + 1 < TX_NODES, "ring aliasing");
_Static_assert(RX_AHEAD > GUARD && TX_AHEAD > GUARD, "relink margin");

static volatile uint32_t *const d = (volatile uint32_t *)0x40300000u;
static volatile uint32_t *const dma = (volatile uint32_t *)0x40130000u;
static volatile uint32_t *const rx_ch = (volatile uint32_t *)0x40130100u;
static volatile uint32_t *const tx_ch = (volatile uint32_t *)0x40130120u;
// RX slots live outside the image, as on the bench (CAPTURE_MS each).
static volatile uint32_t *const rx_slots = (volatile uint32_t *)MEM_RX_SLOTS;
_Static_assert(4u * CAPTURE_SLOTS * CAPTURE_WORDS <= MEM_RX_SLOTS_SIZE, "RX slots past their area");

struct node {
    uint32_t source, dest, next, control;
};
_Alignas(16) static volatile struct node rx_nodes[RX_NODES], tx_nodes[TX_NODES];
_Alignas(4) static struct stereo tx_slots[TX_NODES][PCM_BLOCK];
static struct stereo queue[QUEUE];
static unsigned queue_head, queue_count;

static struct engine_config cfg;
static unsigned status;
static bool running, stopping, silent, primed;
// TX block of an empty queue not yet known to be an underrun: it counts only
// if playback data arrives again. A host that stops sending before closing
// the stream empties the queue too, and that is not a fault.
static uint32_t starved;
static uint32_t rx_active, rx_tail, tx_active, tx_tail, tx_step, last_rate, last_progress;
static uint32_t depth_sum, depth_polls;
// TX rate control: Q30 step per frame of mean depth error, and the integral
// limit (about 6 percent).
static const int32_t TX_KP = 100000, TX_KI = 2700, TX_TRIM = 1 << 26;
// Half of the signed 20-bit ADC range.
static const int32_t HOWL = 1 << 18;
static int32_t trim;
static uint32_t rspl; // codec 0xe4 while both resamplers run
static unsigned tx_shift, howl_blocks;
static uint32_t howl_checked;
static struct engine_stats stats;

static void fail(unsigned code) {
    if (!status)
        status = code;
}

static void barrier(void) {
    __asm volatile("dsb" ::: "memory");
}

static void settle(void) {
    barrier();
    for (unsigned i = 0; i < 500; i++)
        __asm volatile("nop");
}

// Write, settle and read back one codec word.
static bool set(unsigned reg, uint32_t value) {
    d[reg] = value;
    settle();
    return d[reg] == value;
}

static uint32_t addr(volatile struct node *n) {
    return (uint32_t)(uintptr_t)n;
}

static uint32_t rx_slot(uint32_t seq) {
    return (uint32_t)(uintptr_t)(rx_slots + (seq % CAPTURE_SLOTS) * CAPTURE_WORDS);
}

static bool channel_clear(volatile uint32_t *ch) {
    return !ch[SRC] && !ch[DST] && !ch[LLI] && !ch[CTRL] && !ch[CFG];
}

static bool baseline(void) {
    return !d[CONFIG] && !d[FLUSH] && d[THRESHOLD] == 0x44 && !d[RX_COUNT] &&
           (d[TX_STATUS] == 0x10 || d[TX_STATUS] == 0x20) && d[MODE] == 1 && !d[SYNC] &&
           !d[CLOCK] && d[RESET] == 63 && d[ADC] == ADC_IDLE && d[ADC0] == 8 && !d[IIR_CFG] &&
           d[DAC] == DAC_OFF && !d[GAIN0] && !d[GAIN1] && !d[GAIN_UPDATE] && !d[RSPL] &&
           !d[TX_STEP] && !d[RX_STEP] && !dma[DMA_TC] && !dma[DMA_ERROR] &&
           dma[DMA_ENABLED] == 0xc0 && dma[DMA_GLOBAL] == 0xff1 && channel_clear(rx_ch) &&
           channel_clear(tx_ch) && !dma[0x210 / 4] &&
           *(const volatile uint32_t *)0x400000a4u == 0x202 &&
           *(const volatile uint32_t *)0x400000acu == 0x0a418820;
}

// Fill the next TX block from the queue. A short queue plays zeros.
static void render(struct stereo *out) {
    // After an empty queue, wait for the target depth before playing again.
    if (queue_count >= QUEUE_TARGET)
        primed = true;
    if (!primed || queue_count < PCM_BLOCK || stopping) {
        for (unsigned i = 0; i < PCM_BLOCK; i++)
            out[i] = (struct stereo){0, 0};
        if (primed && !stopping)
            starved = tx_tail ? tx_tail : 1;
        primed = false;
        silent = true;
        return;
    }
    bool zero = true;
    for (unsigned i = 0; i < PCM_BLOCK; i++) {
        out[i] = queue[queue_head];
        zero = zero && !out[i].left && !out[i].right;
        queue_head = (queue_head + 1) % QUEUE;
    }
    queue_count -= PCM_BLOCK;
    silent = zero;
}

static void rx_node(uint32_t seq) {
    rx_nodes[seq % RX_NODES] = (struct node){FIFO, rx_slot(seq), 0, RX_CTRL | TERMINAL};
}

static void tx_node(uint32_t seq) {
    struct stereo *slot = tx_slots[seq % TX_NODES];
    render(slot);
    tx_nodes[seq % TX_NODES] =
        (struct node){(uint32_t)(uintptr_t)slot, FIFO, 0, TX_CTRL | TERMINAL};
}

// Find the active node from the link register: the hardware processing
// node a holds the address of node a + 1.
static bool track(volatile uint32_t *ch, volatile struct node *nodes, unsigned count,
                  uint32_t *active, uint32_t tail) {
    const uint32_t link = ch[LLI];
    if (!link)
        return false; // on the terminal node: the chain is about to end
    for (uint32_t a = *active; a < tail; a++)
        if (link == addr(&nodes[(a + 1) % count])) {
            *active = a;
            return true;
        }
    return false;
}

static bool extend(volatile struct node *nodes, unsigned count, uint32_t active, uint32_t *tail,
                   uint32_t control, void (*build)(uint32_t)) {
    if (*tail - active < GUARD)
        return false;
    const uint32_t next = *tail + 1;
    build(next);
    barrier();
    volatile struct node *old = &nodes[*tail % count];
    old->control = control;
    old->next = addr(&nodes[next % count]);
    barrier();
    *tail = next;
    return true;
}

static bool set_tx_step(uint32_t step) {
    // Bit 3 is DAC_PHASE_UPD: a rising edge applies the new TX step.
    return set(RSPL, rspl & ~0x8u) && set(TX_STEP, step) && set(RSPL, rspl);
}

bool capture_set_step(uint32_t step_q30) {
    if (!running || stopping)
        return false;
    // Bit 8 is ADC_PHASE_UPD: a rising edge applies the new RX step. Bit 6
    // (ADC_EN) stays set; clearing it restarts the RX resampler and leaves a
    // run of zeros in the capture at every update (T1, 2026-12-18).
    rspl |= 0x100u;
    if (!set(RSPL, rspl & ~0x100u) || !set(RX_STEP, step_q30) || !set(RSPL, rspl)) {
        fail(60);
        return false;
    }
    return true;
}

uint32_t capture_active_block(void) {
    return running && !stopping && !status ? rx_active : UINT32_MAX;
}

uint32_t capture_written(void) {
    if (capture_active_block() == UINT32_MAX)
        return 0;
    // The RX channel's destination advances through the active slot as the
    // DMA writes it (PL080 layout, docs/codec-interface.md).
    const uint32_t at = rx_ch[DST], base = rx_slot(rx_active);
    return at >= base && at < base + 4u * CAPTURE_WORDS ? (at - base) / 4u : 0;
}

const volatile uint32_t *capture_slot(unsigned slot) {
    return rx_slots + (slot % CAPTURE_SLOTS) * CAPTURE_WORDS;
}

volatile uint32_t *capture_slot_rewrite(unsigned slot) {
    return rx_slots + (slot % CAPTURE_SLOTS) * CAPTURE_WORDS;
}

static bool start_dma(void) {
    // Step 1: rings and mode.
    rx_active = tx_active = 0;
    for (uint32_t seq = 0; seq <= RX_AHEAD; seq++) {
        rx_node(seq);
        if (seq)
            rx_nodes[(seq - 1) % RX_NODES] =
                (struct node){FIFO, rx_slot(seq - 1), addr(&rx_nodes[seq % RX_NODES]), RX_CTRL};
    }
    rx_tail = RX_AHEAD;
    for (uint32_t seq = 0; seq <= TX_AHEAD; seq++) {
        tx_node(seq);
        if (seq) {
            tx_nodes[(seq - 1) % TX_NODES].control = TX_CTRL;
            tx_nodes[(seq - 1) % TX_NODES].next = addr(&tx_nodes[seq % TX_NODES]);
        }
    }
    tx_tail = TX_AHEAD;
    barrier();
    if (!set(MODE, 5))
        return fail(50), false;
    // Step 2: RX channel.
    rx_ch[SRC] = FIFO;
    rx_ch[DST] = rx_slot(0);
    rx_ch[LLI] = addr(&rx_nodes[1]);
    rx_ch[CTRL] = RX_CTRL;
    barrier();
    if (rx_ch[SRC] != FIFO || rx_ch[DST] != rx_slot(0) || rx_ch[LLI] != addr(&rx_nodes[1]) ||
        (rx_ch[CTRL] != RX_CTRL && rx_ch[CTRL] != (RX_CTRL & ~0xfffu)) || rx_ch[CFG])
        return fail(51), false;
    rx_ch[CFG] = 0x1001;
    settle();
    if (rx_ch[CFG] != 0x1001 && rx_ch[CFG] != 0x21001)
        return fail(52), false;
    if (dma[DMA_ENABLED] != 0xc1 || dma[DMA_TC] || dma[DMA_ERROR])
        return fail(52), false;
    // Step 3: resamplers.
    tx_step = tx_rate_q30(93750);
    stats.step = tx_step;
    if (d[RSPL] || d[TX_STEP] || d[RX_STEP] || !set(RX_STEP, (uint32_t)RX_NOMINAL_Q30) ||
        !set(TX_STEP, tx_step) || !set(RSPL, 0x8e) || !set(RSPL, 0xce))
        return fail(53), false;
    // Step 4: ADC path.
    if (!set(RESET, 61) || !set(RESET, 63) || !set(ADC, 0x87d) || !set(CONFIG, 5) ||
        !set(FLUSH, 1) || !set(FLUSH, 0) || !set(CONFIG, 0x17))
        return fail(54), false;
    d[RESET] = 56;
    if (d[RESET] != 56 || !set(RESET, 63))
        return fail(54), false;
    // Step 5: TX channel.
    if (!channel_clear(tx_ch) || dma[DMA_ENABLED] != 0xc1 || d[DAC] != DAC_OFF || d[GAIN0] ||
        d[GAIN1])
        return fail(55), false;
    tx_ch[SRC] = tx_nodes[0].source;
    tx_ch[DST] = FIFO;
    tx_ch[LLI] = addr(&tx_nodes[1]);
    tx_ch[CTRL] = TX_CTRL;
    barrier();
    tx_ch[CFG] = 0x841;
    settle();
    if ((tx_ch[CFG] != 0x841 && tx_ch[CFG] != 0x20841) || dma[DMA_ENABLED] != 0xc3)
        return fail(55), false;
    // Step 6: TX prefill.
    if (!set(CONFIG, 0x37) || tx_ch[CTRL] != TX_CTRL - 4 || tx_ch[LLI] != addr(&tx_nodes[1]))
        return fail(56), false;
    // Steps 7 and 8: TX resampler, DAC and gain.
    rspl = 0xcf;
    if (!set(RSPL, rspl) || !set(DAC, DAC_OFF + 7) || d[CONFIG] != 0x37 || d[TX_STATUS] != 0x24 ||
        !set(GAIN_UPDATE, 0) || !set(GAIN0, cfg.dac_gain | GAIN_SEL) ||
        !set(GAIN1, cfg.dac_gain | GAIN_SEL) || !set(GAIN_UPDATE, 1))
        return fail(57), false;
    // Step 9: ADC on, both directions running.
    if (!set(ADC, cfg.adc_cfg) || !set(CONFIG, 0x3f) || d[ADC0] != ((cfg.mic_gain << 8) | 0x88))
        return fail(58), false;
    return true;
}

// The IIR stages go in before IIR_A is enabled, so it never runs on the
// memory's previous contents; the route stays off until engine_mic_filter.
// IIR_A runs all eight stages whatever the count in IIR_CFG (T1, 2026-12-21:
// an unstable stage 7 saturated the capture with the count at 4), so the
// stages after the configured ones are written as pass-through (b0 = 1.0).
// The memory keeps random contents after power-up.
// Kept out of engine_start, whose code must fit the start region.
__attribute__((noinline)) static bool load_mic_iir(void) {
    bool loaded = true;
    for (unsigned s = 0; s < IIR_STAGES; s++)
        for (unsigned k = 0; k < 5; k++) {
            const uint32_t word = s < cfg.mic_stages ? (uint32_t)cfg.mic_iir[s][k]
                                  : k == 4           ? 0x08000000u
                                                     : 0;
            d[IIR_A + 5 * s + k] = word;
            loaded = loaded && d[IIR_A + 5 * s + k] == word;
        }
    return loaded && (!cfg.mic_stages || set(IIR_CFG, IIR_A_ON | cfg.mic_stages << 15));
}

bool engine_start(const struct engine_config *config) {
    status = 0;
    stats = (struct engine_stats){0};
    starved = 0;
    depth_sum = depth_polls = 0;
    trim = 0;
    tx_shift = howl_blocks = 0;
    howl_checked = 0;
    queue_head = queue_count = 0;
    stopping = primed = false;
    silent = true;
    cfg = *config;
    if (cfg.mic_gain >= (1u << 20) || cfg.dac_gain >= (1u << 20) || (cfg.adc_cfg & ~0x1fffu) ||
        (cfg.adc_cfg & 7u) != 7u || cfg.mic_stages > IIR_STAGES ||
        (cfg.mic_stages && !cfg.mic_iir)) {
        fail(48);
        return false;
    }
    if (!baseline()) {
        fail(49);
        return false;
    }
    // Section 5c step 7: microphone gain with its latch bit.
    if (!set(ADC0, (cfg.mic_gain << 8) | 8) || !set(ADC0, (cfg.mic_gain << 8) | 0x88)) {
        fail(47);
        set(ADC0, 8);
        return false;
    }
    if (!load_mic_iir()) {
        fail(72);
        set(IIR_CFG, 0);
        set(ADC0, 8);
        return false;
    }
    running = true;
    last_rate = last_progress = timer0_sample();
    if (!start_dma()) {
        engine_stop();
        return false;
    }
    return true;
}

// PI control of the TX step from the mean queue depth over each period.
// The integral term finds the clock ratio between the USB host and the codec;
// the proportional term settles the depth. One frame of error is about 60 ppm.
static void adjust_tx(void) {
    depth_sum += queue_count;
    depth_polls++;
    if ((last_rate - timer0_sample()) < 16u * TX_PERIOD)
        return;
    last_rate = timer0_sample();
    const int32_t mean = (int32_t)(depth_sum / depth_polls);
    depth_sum = depth_polls = 0;
    stats.fifo = (uint32_t)mean;
    if (!primed)
        return; // no playback: hold the step and the learned ratio
    const int32_t error = mean - (int32_t)QUEUE_TARGET;
    trim += error * TX_KI;
    if (trim > TX_TRIM)
        trim = TX_TRIM;
    if (trim < -TX_TRIM)
        trim = -TX_TRIM;
    int64_t step = (int64_t)tx_rate_q30(93750) + trim + (int64_t)error * TX_KP;
    if (step < TX_MIN)
        step = TX_MIN;
    if (step > TX_MAX)
        step = TX_MAX;
    // Each bypassed DAC half-band stage doubles the rate the resampler feeds.
    step >>= tx_shift;
    if ((uint32_t)step != tx_step) {
        tx_step = (uint32_t)step;
        stats.step = tx_step;
        if (!set_tx_step(tx_step))
            fail(61);
        stats.rate_updates++;
    }
}

// Whether ADC config routes channel 0 to the DAC at an audible gain: bit 11
// takes the sidetone from the unused channel 1, and gain code 31 mutes it.
static bool sidetone_on(uint32_t adc_cfg) {
    return !(adc_cfg & 0x800u) && ((adc_cfg >> 3) & 31u) != 31u;
}

// Feedback guard. Without the CPU in the loop, feedback can only run through
// the codec sidetone, so 80 ms of consecutive RX blocks with a sample above
// half of the 20-bit range mute the sidetone and the session goes on. With
// the sidetone off, loud capture does not stop the engine: a shout into the
// microphone clipped it for about a second and ended playback (T1,
// 2026-12-21). A loop through the host is the host's, as with any headset.
enum { HOWL_MUTE = 80 / CAPTURE_MS };
static bool howl(void) {
    if (!rx_active || howl_checked == rx_active)
        return true;
    howl_checked = rx_active;
    const volatile uint32_t *block = rx_slots + ((rx_active - 1) % CAPTURE_SLOTS) * CAPTURE_WORDS;
    bool loud = false;
    for (unsigned i = 0; i < CAPTURE_WORDS && !loud; i++) {
        const int32_t sample = (int32_t)(block[i] << 12) >> 12;
        loud = sample > HOWL || sample < -HOWL;
    }
    howl_blocks = loud ? howl_blocks + 1 : 0;
    if (howl_blocks > (stats.howl & 0xffffu))
        stats.howl = (stats.howl & ~0xffffu) | howl_blocks;
    if (howl_blocks >= HOWL_MUTE && sidetone_on(cfg.adc_cfg)) {
        const uint32_t muted = cfg.adc_cfg | 0xf8u;
        if (!set(ADC, muted)) {
            fail(68);
            return false;
        }
        cfg.adc_cfg = muted;
        if (stats.howl < 0xffff0000u)
            stats.howl += 0x10000u;
        howl_blocks = 0;
    }
    return true;
}

uint32_t engine_adc_cfg(void) {
    return cfg.adc_cfg;
}

bool engine_mic_filter(bool on) {
    if (!running || stopping || !cfg.mic_stages)
        return false;
    const uint32_t now = d[ADC0];
    if (!set(ADC0, on ? now | IIR_ROUTE : now & ~IIR_ROUTE)) {
        fail(73);
        return false;
    }
    return true;
}

bool engine_mic_filtered(void) {
    return running && (d[ADC0] & IIR_ROUTE);
}

bool engine_variant(uint32_t dac_bits, uint32_t adc_cfg, unsigned shift) {
    if (!running || stopping || status || (dac_bits & ~0x3800u) || shift > 3 ||
        (adc_cfg & ~0x1fffu) || (adc_cfg & 7u) != 7u)
        return false;
    const uint32_t base = tx_step << tx_shift;
    tx_shift = shift;
    tx_step = base >> shift;
    stats.step = tx_step;
    if (!set_tx_step(tx_step) || !set(DAC, (DAC_OFF + 7) | dac_bits) || !set(ADC, adc_cfg)) {
        fail(69);
        return false;
    }
    return true;
}

bool engine_dac_gain(uint32_t word) {
    if (!running || stopping || status || word >= (1u << 20))
        return false;
    if (!set(GAIN_UPDATE, 0) || !set(GAIN0, word | GAIN_SEL) || !set(GAIN1, word | GAIN_SEL) ||
        !set(GAIN_UPDATE, 1)) {
        fail(70);
        return false;
    }
    cfg.dac_gain = word;
    return true;
}

bool engine_sidetone(uint32_t adc_cfg) {
    if (!running || stopping || status || (adc_cfg & ~0x1fffu) || (adc_cfg & 7u) != 7u)
        return false;
    if (!set(ADC, adc_cfg)) {
        fail(71);
        return false;
    }
    cfg.adc_cfg = adc_cfg;
    return true;
}

static void rx_build(uint32_t seq) {
    rx_node(seq);
}

static void tx_build(uint32_t seq) {
    tx_node(seq);
}

void engine_poll(void) {
    if (!running || stopping || status)
        return;
    if (dma[DMA_ERROR] || dma[DMA_TC]) {
        fail(62);
        return;
    }
    if (!track(rx_ch, rx_nodes, RX_NODES, &rx_active, rx_tail) ||
        !track(tx_ch, tx_nodes, TX_NODES, &tx_active, tx_tail)) {
        fail(63);
        return;
    }
    while (rx_tail - rx_active < RX_AHEAD)
        if (!extend(rx_nodes, RX_NODES, rx_active, &rx_tail, RX_CTRL, rx_build)) {
            fail(64);
            return;
        }
    while (tx_tail - tx_active < TX_AHEAD)
        if (!extend(tx_nodes, TX_NODES, tx_active, &tx_tail, TX_CTRL, tx_build)) {
            fail(65);
            return;
        }
    // TX completes a node every millisecond. A stalled DMA is a fault.
    if (tx_active != stats.tx_blocks) {
        stats.tx_blocks = tx_active;
        last_progress = timer0_sample();
    } else if (last_progress - timer0_sample() > 16u * STALL_MS) {
        fail(67);
        return;
    }
    stats.rx_blocks = rx_active;
    if (!howl())
        return;
    adjust_tx();
}

void engine_play(const struct stereo *frames, unsigned count) {
    if (starved) {
        stats.underruns++;
        stats.last_underrun = starved;
        starved = 0;
    }
    for (unsigned i = 0; i < count; i++) {
        if (queue_count == QUEUE) {
            stats.dropped += count - i;
            return;
        }
        queue[(queue_head + queue_count) % QUEUE] = frames[i];
        queue_count++;
    }
}

void engine_flush(void) {
    starved = 0; // the host closed the stream
    queue_head = queue_count = 0;
    primed = false;
}

bool engine_tx_silent(void) {
    return silent;
}

static bool chain_ended(void) {
    return (dma[DMA_TC] & 3u) == 3u;
}

static void teardown(void) {
    // Section 5b steps 3 to 5 and 5d steps 1 to 6.
    bool ok = set(GAIN_UPDATE, 0) && set(GAIN0, 0) && set(GAIN1, 0) && set(GAIN_UPDATE, 1) &&
              set(GAIN_UPDATE, 0);
    ok = set(CONFIG, 0) && ok;
    tx_ch[CFG] = 0;
    rx_ch[CFG] = 0;
    settle();
    ok = set(DAC, DAC_OFF) && ok;
    dma[DMA_TC_CLEAR] = 3;
    dma[DMA_ERROR_CLEAR] = 3;
    for (unsigned i = SRC; i <= CTRL; i++)
        tx_ch[i] = rx_ch[i] = 0;
    barrier();
    if ((dma[DMA_ENABLED] & 3u) || !channel_clear(tx_ch) || !channel_clear(rx_ch))
        ok = false;
    if ((d[RSPL] & ~0x1cfu) || d[CONFIG])
        ok = false;
    ok = set(RSPL, 0) && set(TX_STEP, 0) && set(RX_STEP, 0) && ok;
    // Section 5d step 4: the ADC goes back through 0x187e to idle.
    ok = set(RESET, 63) && set(ADC, ADC_ACTIVE & ~1u) && set(ADC, ADC_IDLE) && ok;
    ok = set(FLUSH, 1) && set(FLUSH, 0) && ok;
    // Section 5b step 6: mode 1 only once channel 0 is off and TX is clear.
    if (dma[DMA_ENABLED] == 0xc0 && d[DAC] == DAC_OFF)
        ok = set(MODE, 1) && ok;
    else
        ok = false;
    ok = set(FLUSH, 2) && set(FLUSH, 0) && ok;
    // Section 5d step 6: microphone gain back to the loader value. This also
    // takes the microphone off the IIR before IIR_A goes back off.
    if (!(set(ADC0, 8) && set(ADC0, 0x88) && set(ADC0, 8)))
        ok = set(ADC0, 8) && set(ADC0, 0x88) && set(ADC0, 8) && ok;
    ok = set(IIR_CFG, 0) && ok;
    if (d[TX_STATUS] != 0x20)
        ok = false;
    if (!ok)
        fail(70);
}

void engine_stop(void) {
    if (!running)
        return;
    // Stop extending and let both chains end on silence (section 5b step 2).
    stopping = true;
    const uint32_t start = timer0_sample();
    for (unsigned i = 0; i < TX_NODES; i++)
        if (i != tx_active % TX_NODES)
            for (unsigned j = 0; j < PCM_BLOCK; j++)
                tx_slots[i][j] = (struct stereo){0, 0};
    barrier();
    while (!chain_ended() && start - timer0_sample() < DRAIN_TICKS) {
    }
    if (!chain_ended())
        fail(66);
    teardown();
    running = false;
}

bool engine_running(void) {
    return running && !stopping;
}

unsigned engine_status(void) {
    return status;
}

void engine_stats(struct engine_stats *out) {
    *out = stats;
}
