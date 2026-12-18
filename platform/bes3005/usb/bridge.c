// T1 RAM fixture. Polling only. DMA-10, AUDIO-05. Default image accepts only silence.
#include "bridge.h"
#include "../dma_lab.h"
#include "../timer0.h"
#include "pcm.h"
#ifdef KOZA_CONTINUITY
#include "continuity.h"
#if defined(LIVE_PLAY) || !defined(KOZA_USB_MIXER)
#error Only digital mixer allowed
#endif
static struct continuity input_seq, completed_seq;
static void encode_seq(uint16_t *out, const struct continuity *s) {
    const uint32_t fields[] = {s->frames,     s->next,    s->errors, s->first_expected,
                               s->first_seen, s->silence, s->padding};
    for (unsigned i = 0; i < 7; ++i) {
        out[2 * i] = (uint16_t)fields[i];
        out[2 * i + 1] = (uint16_t)(fields[i] >> 16);
    }
}
#endif

// Local tone source for the Unicorn fixture only. No USB timing or analog IO.
#ifdef KOZA_SIM_TONE
#include "tone.h"
static struct tone diagnostic;
void bridge_tone(unsigned channel);
#endif

#ifdef KOZA_STREAM
#if defined(KOZA_SIM_TONE) || (defined(KOZA_SIM_STREAM) && !defined(KOZA_USB_HOST_TEST))
#error Invalid streaming fixture
#endif
#include "output.h"
#ifdef KOZA_USB_EQ
#include "equalizer.h"
static struct equalizer eq;
void bridge_key(unsigned pressed, uint32_t ms) {
    eq_key(&eq, pressed != 0, ms);
}
#endif
static struct output level;
static unsigned target;
static unsigned starts, amplitude, residual, stop_reason;
enum { STREAM_LIMIT = 86400000, TAIL = OUTPUT_RAMP_FRAMES / PCM_BLOCK + 2 };
static unsigned end_block = STREAM_LIMIT;
#define BLOCKS end_block
#endif

enum {
#ifdef KOZA_SIM_TONE
    BLOCKS = TONE_BLOCKS,
#elif !defined(KOZA_STREAM)
    BLOCKS = BRIDGE_PACKETS,
#endif
    RING = 4,
    RATE = 57,
    PHASE = 58,
    FIFO = 0x4030001c,
    EMPTY = 16,
    MODE = 12,
    ENGINE = 35,
    TX = 6,
    OFF = 0x150200,
    WAIT = 0,
    ACTIVE = 1,
    SUCCESS = BRIDGE_SUCCESS
};
static volatile uint32_t *const d = (volatile uint32_t *)0x40300000;
static struct pcm stream;
_Alignas(4) static struct stereo slots[2][PCM_BLOCK];
struct node {
    uint32_t source, dest, next, control;
};
_Alignas(16) static volatile struct node nodes[RING];
static const uint32_t control = 0x84240060u;
static uint32_t start, last_tc;
static unsigned peak, updates;
static unsigned state, received, done, rendered, elapsed;
_Static_assert(sizeof(slots[0]) == 192 && sizeof(struct node) == 16, "T1 layout");

static void settle(void) {
    barrier();
    for (unsigned i = 0; i < 500; i++)
        __asm volatile("nop");
}
static uint32_t source(unsigned i) {
    return (uint32_t)(uintptr_t)slots[i & 1u];
}
static uint32_t link_after(unsigned i) {
    return i < BLOCKS - 1 ? (uint32_t)(uintptr_t)&nodes[i % RING] : 0;
}
static int baseline(void) {
#ifdef KOZA_STREAM
    const int ready = idle_with_count(residual);
#else
    const int ready = idle();
#endif
    return ready && !d[0] && !d[1] && d[2] == 68 && !d[5] && d[TX] == EMPTY && d[MODE] == 1 &&
           !d[15] && !d[16] && d[18] == 63 && d[32] == 0x87c && d[ENGINE] == OFF && !d[RATE] &&
           !d[PHASE] && !d[59] && *(const volatile uint32_t *)0x400000a4 == 0x202 &&
           *(const volatile uint32_t *)0x400000ac == 0x0a418820;
}
static void finish(unsigned result) {
#ifdef KOZA_SIM_TONE
    if (result == SUCCESS) {
        if (dac_event_apply(&diagnostic.dac, DAC_DRAINED) != DAC_REASSERT_MUTE ||
            dac_event_apply(&diagnostic.dac, DAC_MUTED) != DAC_SHUT_DOWN)
            result = 24;
    }
    if (result != SUCCESS)
        dac_event_apply(&diagnostic.dac, DAC_FAILURE);
#endif
    if (state == ACTIVE) {
        elapsed = start - timer0_sample();
        d[0] = 0;
        settle();
        dma[CHANNEL_CONFIG] = 0;
        settle();
        d[ENGINE] = OFF;
        settle();
        d[RATE] = 0;
        settle();
        d[PHASE] = 0;
        settle();
        d[MODE] = 1;
        settle();
        if ((dma[ENABLED] & 1u) || dma[CHANNEL_CONFIG]) {
#ifdef KOZA_SIM_TONE
            dac_event_apply(&diagnostic.dac, DAC_FAILURE);
#endif
            state = 21;
            return;
        }
        if (dma[RAW_TC] & 1u)
            dma[TC_CLEAR] = 1;
        if (dma[RAW_ERROR] & 1u)
            dma[ERROR_CLEAR] = 1;
        dma[LINK] = 0;
        dma[CONTROL] = 0;
        dma[SOURCE] = 0;
        dma[DESTINATION] = 0;
        if (d[TX] != EMPTY) {
            d[1] = 2;
            settle();
            d[1] = 0;
            settle();
            if (result == SUCCESS)
                result = 22;
        }
#ifdef KOZA_STREAM
        // A cancelled transfer can retain the read-only remaining word count.
        // Only accept a count from this channel after a verified disable.
        stop_reason = result;
        residual = dma[CONTROL];
        if (residual > 96) {
            state = 23;
            return;
        }
#endif
        if (!baseline())
            result = 23;
    }
#ifdef KOZA_SIM_TONE
    if (result == SUCCESS)
        dac_event_apply(&diagnostic.dac, DAC_POWERED_DOWN);
    else if (diagnostic.dac.request != DAC_EMERGENCY)
        dac_event_apply(&diagnostic.dac, DAC_FAILURE);
#endif
    state = result;
}
void bridge_cancel(void) {
    if (state == ACTIVE || (state == WAIT && received))
        finish(20);
}
#ifdef KOZA_STREAM
// Linux may stop sending packets before it selects alternate setting 0.
// Only the explicit close can acknowledge starvation. DMA faults remain latched.
void bridge_interface_close(void) {
    bridge_cancel();
    if (state == 14 && baseline())
        state = 20;
}

// Start a fresh session only after a clean stop or an interface close.
// Errors remain latched. Priming overwrites both DMA slots before begin().
void bridge_open(void) {
    if ((state != SUCCESS && state != 20 && state != WAIT) || !baseline())
        return;
    stream = (struct pcm){0};
    level = (struct output){0};
#ifdef KOZA_USB_EQ
    eq_start(&eq);
#endif
    target = amplitude = 0;
    end_block = STREAM_LIMIT;
    start = last_tc = peak = updates = 0;
    received = done = rendered = elapsed = 0;
    state = WAIT;
}

void bridge_gain(unsigned gain_q15) {
    if (state <= ACTIVE && end_block == STREAM_LIMIT && rendered < STREAM_LIMIT - TAIL) {
        if (gain_q15 > OUTPUT_UNITY)
            finish(26);
        else
            target = gain_q15;
    }
}

// The source must keep delivering PCM for the fade and two silent blocks.
void bridge_stop(void) {
    if (state == ACTIVE && end_block == STREAM_LIMIT && rendered < STREAM_LIMIT - TAIL) {
        target = 0;
        end_block = rendered + TAIL;
    }
}
#endif
#ifndef KOZA_SIM_TONE
// Nominal 2.5 percent correction. Once per eight packets, compare cumulative
// FIFO removal with the USB input timeline. Limit the phase to AUDIO-07.
static void adjust(void) {
    uint32_t remaining = dma[CONTROL] & 0xfffu;
    uint32_t queued = d[TX] - EMPTY;
    if (!remaining || remaining > 96 || queued > 4 || remaining != (dma[CONTROL] & 0xfffu) ||
        dma[RAW_TC])
        return;
    unsigned actual = (done + 1) * 96 - remaining - queued;
    unsigned goal = (received - 3) * 96;
#ifdef KOZA_STREAM
    // Cumulative halfwords wrap after about 12 hours. Compare modulo 2^32.
    unsigned behind = goal - actual;
    unsigned ahead = actual - goal;
    unsigned error = behind < ahead ? behind : ahead;
#else
    unsigned error = actual > goal ? actual - goal : goal - actual;
#endif
    if (error > peak)
        peak = error;
    if (error > 80) {
        finish(16);
        return;
    }
    // One word of error over eight milliseconds is 1/768 of full rate.
#ifdef KOZA_STREAM
    int correction = (behind < ahead ? (int)error : -(int)error) * 1398101;
#else
    int correction = ((int)goal - (int)actual) * 1398101;
#endif
    int factor = 1100585370 + correction;
    if (factor < 0x3e000000)
        factor = 0x3e000000;
    if (factor > 0x44000000)
        factor = 0x44000000;
    d[RATE] = 7;
    settle();
    d[PHASE] = (uint32_t)factor;
    settle();
    d[RATE] = 15;
    settle();
    if (d[PHASE] != (uint32_t)factor || d[RATE] != 15) {
        finish(19);
        return;
    }
    updates++;
}
#endif
static int render(void) {
#ifdef KOZA_SIM_TONE
    if (!tone_render(&diagnostic, slots[rendered & 1u]))
        return 0;
#else
    if (pcm_render(&stream, slots[rendered & 1u]) != PCM_BLOCK)
        return 0;
#ifdef KOZA_STREAM
#ifdef KOZA_USB_EQ
    eq_render(&eq, slots[rendered & 1u]);
#endif
    if (rendered >= STREAM_LIMIT - TAIL)
        target = 0;
    if (!output_target(&level, target) || !output_render(&level, slots[rendered & 1u], PCM_BLOCK))
        return 0;
    unsigned maximum = 0;
    for (unsigned i = 0; i < PCM_BLOCK; ++i) {
        const struct stereo sample = slots[rendered & 1u][i];
        unsigned l = sample.left < 0 ? -sample.left : sample.left;
        unsigned r = sample.right < 0 ? -sample.right : sample.right;
        if (l > maximum)
            maximum = l;
        if (r > maximum)
            maximum = r;
    }
    amplitude = maximum;
#endif
#endif
    barrier();
    rendered++;
    return 1;
}
#ifdef KOZA_SIM_TONE
void bridge_tone(unsigned channel) {
    if (state != WAIT || received)
        return;
    diagnostic.channel = (enum tone_channel)channel;
    dac_event_apply(&diagnostic.dac, DAC_APPROVED);
    dac_event_apply(&diagnostic.dac, DAC_MUTED);
    dac_event_apply(&diagnostic.dac, DAC_STABLE_WITH_SILENCE);
    dac_event_apply(&diagnostic.dac, DAC_UNMUTED);
    if ((channel != TONE_LEFT && channel != TONE_RIGHT) || !render() || !render())
        finish(5);
    else
        received = BLOCKS;
}
#else
void bridge_packet(const int16_t *samples) {
    if (state > ACTIVE || received == BLOCKS)
        return;
    if (!samples) {
        finish(17);
        return;
    }
#ifndef KOZA_STREAM
    for (unsigned i = 0; i < 96; i++)
        if (samples[i]) {
            finish(3);
            return;
        }
#endif
    for (unsigned i = 0; i < 96; i += 12)
        if (!pcm_receive(&stream, (const uint8_t *)(samples + i), 24)) {
            finish(4);
            return;
        }
#ifdef KOZA_CONTINUITY
    for (unsigned i = 0; i < PCM_BLOCK; ++i)
        continuity_sample(&input_seq, samples[2 * i], samples[2 * i + 1]);
#endif
    received++;
    if (received == 2 && (!render() || !render()))
        finish(5);
}
#endif
static void begin(void) {
    if (!baseline() || rendered != 2) {
        finish(5);
        return;
    }
    for (unsigned i = 1; i <= RING; i++)
        nodes[i - 1] = (struct node){source(i), FIFO, link_after(i), control};
    barrier();
    for (unsigned i = 1; i <= RING; i++) {
        volatile struct node *p = &nodes[i - 1];
        if (p->source != source(i) || p->dest != FIFO || p->next != link_after(i) ||
            p->control != control) {
            finish(6);
            return;
        }
    }
    state = ACTIVE;
    start = timer0_sample();
    d[PHASE] = 1100585370;
    settle();
    d[RATE] = 14;
    settle();
    d[MODE] = 5;
    dma[SOURCE] = source(0);
    dma[DESTINATION] = FIFO;
    dma[LINK] = link_after(0);
    dma[CONTROL] = control;
    barrier();
    uint32_t mode = dma[CONTROL];
    uint32_t inactive = 0x84240000u;
#ifdef KOZA_STREAM
    // The old remaining count may still be visible until the channel starts.
    inactive |= residual;
#endif
    if (d[MODE] != 5 || dma[SOURCE] != source(0) || dma[LINK] != link_after(0) ||
        dma[DESTINATION] != FIFO || (mode != control && mode != inactive)) {
        finish(7);
        return;
    }
    dma[CHANNEL_CONFIG] = 0x841;
    settle();
    if (dma[ENABLED] != 0xc1 || dma[RAW_TC] || dma[RAW_ERROR] || d[TX] != EMPTY) {
        finish(8);
        return;
    }
    d[0] = 0x21;
    settle();
    if (d[TX] != 20 || dma[CONTROL] != control - 4) {
        finish(9);
        return;
    }
    d[RATE] = 15;
    settle();
    d[ENGINE] = OFF + 1;
    settle();
    if (d[ENGINE] != OFF + 1) {
        finish(10);
        return;
    }
    last_tc = timer0_sample();
    d[0] = 0x29;
#ifdef KOZA_STREAM
    ++starts;
#endif
}
static int owns_inactive(void) {
    return dma[SOURCE] - source(done) < 192 && dma[LINK] == link_after(done) && !dma[RAW_TC] &&
           !dma[RAW_ERROR];
}
void bridge_poll(void) {
#ifdef KOZA_SIM_TONE
    if (state == WAIT && received == BLOCKS)
#else
    if (state == WAIT && received == 3)
#endif
        begin();
    if (state != ACTIVE)
        return;
#ifdef KOZA_STREAM
    if (dma[RAW_ERROR] || last_tc - timer0_sample() > 28) {
#else
    if (start - timer0_sample() > 49000 || dma[RAW_ERROR] || last_tc - timer0_sample() > 28) {
#endif
        finish(11);
        return;
    }
    if (done == BLOCKS) {
        if (d[TX] == EMPTY)
            finish(SUCCESS);
        return;
    }
    if (dma[RAW_TC] & 1u) {
        done++;
        last_tc = timer0_sample();
        // Break the ring two handoffs before the final descriptor is fetched.
        if (done == BLOCKS - 3) {
            nodes[(BLOCKS - 2) % RING].next = 0;
            barrier();
        }
        if (dma[LINK] != link_after(done) || done > rendered) {
            finish(12);
            return;
        }
        dma[TC_CLEAR] = 1;
        barrier();
#ifdef KOZA_CONTINUITY
        const struct stereo *block = slots[(done - 1u) & 1u];
        for (unsigned i = 0; i < PCM_BLOCK; ++i)
            continuity_sample(&completed_seq, block[i].left, block[i].right);
#endif
        if (done == BLOCKS) {
            if (dma[ENABLED] != 0xc0 || dma[CHANNEL_CONFIG] != 0x840 ||
                dma[SOURCE] != source(done - 1) + 190)
                finish(13);
            return;
        }
        if (done == rendered) {
            finish(14);
            return;
        }
    }
#ifdef KOZA_SIM_TONE
    uint32_t status = d[TX];
    if (status <= EMPTY || status > EMPTY + 4) {
        finish(25);
        return;
    }
#else
    // Process completions first. A changing count defers the same observation
    // to the next poll. Never apply an old correction to a newer packet.
    unsigned due = 3u + 8u * (updates + 1u);
    if (received > due) {
        finish(18);
        return;
    }
    if (received == due) {
        adjust();
        if (state != ACTIVE)
            return;
    }
#endif
    if (rendered < BLOCKS && rendered == done + 1 && received > rendered) {
        if (!owns_inactive() || !render() || !owns_inactive())
            finish(15);
    }
}
void bridge_report(uint16_t *packet) {
    packet[0] = BRIDGE_SIGNATURE;
#ifdef KOZA_CONTINUITY
    encode_seq(packet + 19, &input_seq);
    encode_seq(packet + 33, &completed_seq);
    packet[47] = 0x4354;
#endif
    packet[1] = state;
#ifdef KOZA_SIM_TONE
    packet[2] = (uint16_t)diagnostic.dac.request;
#else
    packet[2] = received;
#endif
    packet[3] = rendered;
    packet[4] = done;
    packet[5] = elapsed;
    packet[6] = stream.playback.silent;
    packet[7] = stream.playback.dropped;
    packet[8] = stream.playback.count;
    packet[9] = peak;
    packet[10] = updates;
#ifdef KOZA_STREAM
    packet[11] = target;
    packet[12] = level.gain_q15;
    packet[13] = starts;
    packet[14] = amplitude;
    packet[15] = residual;
    packet[16] = stop_reason;
#ifdef KOZA_USB_EQ
    packet[17] = (uint16_t)eq.preset;
    packet[18] = eq.events;
#endif
#endif
}
