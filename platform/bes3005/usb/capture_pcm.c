#include "capture_pcm.h"
#include "capture.h"
#include "../../../core/mic_pcm.h"
#include "../../../core/noise_gate.h"
#ifdef KOZA_SPECTRAL_NS
#include "../../../core/spectral_ns.h"
_Static_assert((unsigned)CAPTURE_WORDS == (unsigned)SNS_HOP,
               "one suppression block per capture block");
#endif
#ifdef KOZA_USB_CAPTURE_HW_RATE
#include "rx_rate.h"
#endif
#ifdef KOZA_USB_CAPTURE_TRACK
#include "capture_rate.h"
#endif
#ifdef KOZA_USB_CAPTURE_STATS
#include "capture_stats.h"
#endif

_Static_assert(CAPTURE_WORDS % CAPTURE_PACKET == 0, "Whole USB packets");

#ifdef KOZA_USB_CAPTURE_TRACK
// The interpolating path has its own conversion and no volume control.
void capture_gain(uint32_t value) {
    (void)value;
}
#else
static uint32_t gain = MIC_PCM_PLAIN;
static bool held, gate_on, gate_ready;
static uint32_t noise_mode;
static struct noise_gate gate;
static uint32_t gate_gain; // for the packet being sent, kept across retries

void capture_gain(uint32_t value) {
    gain = value;
}

// The block's level for the noise gate, before the volume.
static uint32_t block_level(uint32_t block) {
    const volatile uint32_t *src = capture_slot(block % CAPTURE_SLOTS);
    uint32_t sum = 0;
    for (unsigned i = 0; i < CAPTURE_WORDS; i++) {
        const int32_t v = mic_pcm(src[i], MIC_PCM_PLAIN);
        sum += (uint32_t)(v < 0 ? -v : v);
    }
    return sum / CAPTURE_WORDS;
}
#endif

#ifdef KOZA_SPECTRAL_NS
// Spectral suppression works whole capture blocks in the main loop, one
// step per poll, and writes each result back over the block it belongs to
// (the output lags its input by one block), so that the packets, the volume
// and the mute read it as they read the codec's words. Packets wait for
// blocks that are final; the capture backlog (CAPTURE_TARGET) leaves room.
// Outside the image (headset.ld .work): sns_init fills all of it.
__attribute__((section(".work"))) static struct sns ns;
static bool ns_on, ns_tables;
static uint32_t ns_next;  // the next block to take in
static uint32_t ns_first; // the stream's first block; output before it is dropped
static uint32_t ns_final; // blocks below this one are final

static void ns_restart(uint32_t first) {
    sns_reset(&ns);
    ns_next = ns_first = ns_final = first;
}

// One step of work; false when the suppression fell too far behind.
static bool ns_work(uint32_t active) {
    if (!ns.step) {
        if (ns_next >= active)
            return true;
        if (active - ns_next >= CAPTURE_SLOTS - 2)
            return false;
        const volatile uint32_t *src = capture_slot(ns_next % CAPTURE_SLOTS);
        int16_t in[SNS_HOP];
        for (unsigned i = 0; i < SNS_HOP; i++)
            in[i] = mic_pcm(src[i], MIC_PCM_PLAIN);
        sns_push(&ns, in);
        ++ns_next;
        return true;
    }
    if (!sns_step(&ns))
        return true;
    const uint32_t done = ns_next - 1u; // the block just taken in
    if (done > ns_first) {
        volatile uint32_t *dst = capture_slot_rewrite((done - 1u) % CAPTURE_SLOTS);
        // Back to codec words: the plain level is the top 16 of 20 bits.
        for (unsigned i = 0; i < SNS_HOP; i++)
            dst[i] = (uint32_t)((int32_t)ns.out[i] * 16) & 0xfffffu;
    }
    ns_final = done;
    return true;
}
#endif

bool capture_noise(uint32_t mode) {
#ifndef KOZA_USB_CAPTURE_TRACK
#ifdef KOZA_SPECTRAL_NS
    if (mode == CAPTURE_SPECTRAL && !ns_tables)
        return false;
    ns_on = mode == CAPTURE_SPECTRAL;
    ns_restart(0);
#else
    if (mode == CAPTURE_SPECTRAL)
        return false;
#endif
    if (mode >= CAPTURE_NOISE_MODES)
        return false;
    noise_mode = mode;
    gate_on = mode == CAPTURE_GATE;
    gate = (struct noise_gate){0};
    gate_ready = false;
    return true;
#else
    return mode == CAPTURE_NOISE_OFF;
#endif
}

uint32_t capture_noise_mode(void) {
#ifndef KOZA_USB_CAPTURE_TRACK
    return noise_mode;
#else
    return CAPTURE_NOISE_OFF;
#endif
}

void capture_init(void) {
#if defined KOZA_SPECTRAL_NS && !defined KOZA_USB_CAPTURE_TRACK
    // CP10 and CP11 full access (Cortex-M4 CPACR) before any FPU instruction.
    *(volatile uint32_t *)0xE000ED88u |= 0xFu << 20;
    __asm volatile("dsb\n isb" ::: "memory");
    sns_init(&ns, 0.25f); // the floor of the gate, -12 dB
    ns_tables = true;
#endif
}

void capture_hold(bool hold) {
#ifndef KOZA_USB_CAPTURE_TRACK
    held = hold;
#else
    (void)hold;
#endif
}

void capture_poll(void) {
    static uint32_t stream, block;
#ifdef KOZA_USB_CAPTURE_TRACK
    static struct capture_rate rate;
#ifdef KOZA_USB_CAPTURE_STATS
    unsigned offset = rate.phase / CAPTURE_ONE;
#endif
#else
    static unsigned offset;
#endif
#ifdef KOZA_USB_CAPTURE_HW_RATE
    static uint32_t boundary;
#endif
    static bool primed;
    uint32_t id = capture_session();
    if (!id) {
        stream = 0;
        return;
    }
    uint32_t active = capture_active_block();
#ifdef KOZA_USB_CAPTURE_STATS
    if (active == UINT32_MAX && stream)
        ++capture_stats.invalid;
    if (active != UINT32_MAX)
        capture_stats.active = active;
#endif
    if (active == UINT32_MAX) {
        stream = 0;
        return;
    }
    if (stream != id || (active >= block && active - block >= CAPTURE_SLOTS)) {
#ifdef KOZA_USB_CAPTURE_STATS
        if (stream == id) {
            ++capture_stats.overruns;
            capture_stats.skipped_packets +=
                (active - block) * (CAPTURE_WORDS / CAPTURE_PACKET) - offset / CAPTURE_PACKET;
        }
#endif
        // Skip the partial block at open or overrun. Never replay stale data.
        stream = id;
        block = active + 1;
#ifdef KOZA_USB_CAPTURE_TRACK
        rate = (struct capture_rate){0};
#else
        offset = 0;
        gate = (struct noise_gate){0};
        gate_ready = false;
#ifdef KOZA_SPECTRAL_NS
        ns_restart(block);
#endif
#endif
#ifdef KOZA_USB_CAPTURE_HW_RATE
        boundary = active;
#endif
        primed = false;
        return;
    }
#ifdef KOZA_USB_CAPTURE_HW_RATE
    // Sample once at each completed block, even when USB is backpressured.
    if (active != boundary && active >= block) {
        boundary = active;
        int32_t excess = 0;
        if (primed) {
            unsigned unread = (active - block) * CAPTURE_WORDS - offset;
            excess = (int32_t)(unread / CAPTURE_PACKET) - CAPTURE_TARGET;
        }
        if (!capture_set_step(rx_rate_q30(excess))) {
            stream = 0;
            return;
        }
    }
#endif
    if (active <= block ||
        (!primed && (active - block < 2 || (active - block) * CAPTURE_MS < CAPTURE_TARGET)))
        return;
#ifdef KOZA_USB_CAPTURE_TRACK
    capture_adjust(&rate, active, block);
    int16_t pcm[CAPTURE_PACKET];
    if (!capture_ready() || !capture_interpolate(&rate, active, block, pcm))
        return;
#else
#ifdef KOZA_SPECTRAL_NS
    if (ns_on) {
        if (!ns_work(active) || (ns_next + 1u < active && !ns_work(active))) {
            stream = 0; // fell behind: start over, as after an overrun
            return;
        }
        if (block >= ns_final)
            return;
    }
#endif
    if (!capture_ready())
        return;
    // The noise gate decides per block, looking at the next block too when
    // it is complete, and moves its gain per packet.
    // A retried packet keeps its gain, so the gate advances once per packet.
    if (gate_on && !gate_ready) {
        if (!offset) {
            const uint32_t level = block_level(block);
            noise_gate_block(&gate, level, block + 1 < active ? block_level(block + 1) : level);
        }
        gate_gain = noise_gate_step(&gate);
        gate_ready = true;
    }
    const uint32_t packet_gain = held      ? 0
                                 : gate_on ? (uint32_t)(((uint64_t)gain * gate_gain) >> 15)
                                           : gain;
    const volatile uint32_t *src = capture_slot(block % CAPTURE_SLOTS) + offset;
    int16_t pcm[CAPTURE_PACKET];
    for (unsigned i = 0; i < CAPTURE_PACKET; i++)
        pcm[i] = mic_pcm(src[i], packet_gain);
#endif
    if (capture_active_block() != active) {
#ifdef KOZA_USB_CAPTURE_STATS
        ++capture_stats.retries;
#endif
        return;
    }
    if (!capture_submit(pcm))
        return;
#ifdef KOZA_USB_CAPTURE_STATS
    ++capture_stats.submitted;
#endif
    primed = true;
#ifdef KOZA_USB_CAPTURE_TRACK
    rate.phase += CAPTURE_PACKET * rate.step;
    if (rate.phase >= CAPTURE_LIMIT) {
        rate.phase -= CAPTURE_LIMIT;
        ++block;
    }
#else
    gate_ready = false;
    offset += CAPTURE_PACKET;
    if (offset == CAPTURE_WORDS) {
        offset = 0;
        ++block;
    }
#endif
}
