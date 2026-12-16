// T1 RAM fixture. Polling only. DMA-10, AUDIO-05. Accept digital silence only.
#include "bridge.h"
#include "../dma_lab.h"
#include "../timer0.h"
#include "pcm.h"

enum {
    BLOCKS = BRIDGE_PACKETS,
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
    return idle() && !d[0] && !d[1] && d[2] == 68 && !d[5] && d[TX] == EMPTY && d[MODE] == 1 &&
           !d[15] && !d[16] && d[18] == 63 && d[32] == 0x87c && d[ENGINE] == OFF && !d[RATE] &&
           !d[PHASE] && !d[59] && *(const volatile uint32_t *)0x400000a4 == 0x202 &&
           *(const volatile uint32_t *)0x400000ac == 0x0a418820;
}
static void finish(unsigned result) {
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
        if (!baseline())
            result = 23;
    }
    state = result;
}
void bridge_cancel(void) {
    if (state == ACTIVE || (state == WAIT && received))
        finish(20);
}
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
    unsigned error = actual > goal ? actual - goal : goal - actual;
    if (error > peak)
        peak = error;
    if (error > 80) {
        finish(16);
        return;
    }
    // One word of error over eight milliseconds is 1/768 of full rate.
    int correction = ((int)goal - (int)actual) * 1398101;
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
static int render(void) {
    if (pcm_render(&stream, slots[rendered & 1u]) != PCM_BLOCK)
        return 0;
    barrier();
    rendered++;
    return 1;
}
void bridge_packet(const int16_t *samples) {
    if (state > ACTIVE || received == BLOCKS)
        return;
    if (!samples) {
        finish(17);
        return;
    }
    for (unsigned i = 0; i < 96; i++)
        if (samples[i]) {
            finish(3);
            return;
        }
    for (unsigned i = 0; i < 96; i += 12)
        if (!pcm_receive(&stream, (const uint8_t *)(samples + i), 24)) {
            finish(4);
            return;
        }
    received++;
    if (received == 2 && (!render() || !render()))
        finish(5);
}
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
    if (d[MODE] != 5 || dma[SOURCE] != source(0) || dma[LINK] != link_after(0) ||
        dma[DESTINATION] != FIFO || (mode != control && mode != 0x84240000u)) {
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
}
static int owns_inactive(void) {
    return dma[SOURCE] - source(done) < 192 && dma[LINK] == link_after(done) && !dma[RAW_TC] &&
           !dma[RAW_ERROR];
}
void bridge_poll(void) {
    if (state == WAIT && received == 3)
        begin();
    if (state != ACTIVE)
        return;
    if (start - timer0_sample() > 49000 || dma[RAW_ERROR] || last_tc - timer0_sample() > 28) {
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
    if (rendered < BLOCKS && rendered == done + 1 && received > rendered) {
        if (!owns_inactive() || !render() || !owns_inactive())
            finish(15);
    }
}
void bridge_report(uint16_t *packet) {
    packet[0] = BRIDGE_SIGNATURE;
    packet[1] = state;
    packet[2] = received;
    packet[3] = rendered;
    packet[4] = done;
    packet[5] = elapsed;
    packet[6] = stream.playback.silent;
    packet[7] = stream.playback.dropped;
    packet[8] = stream.playback.count;
    packet[9] = peak;
    packet[10] = updates;
}
