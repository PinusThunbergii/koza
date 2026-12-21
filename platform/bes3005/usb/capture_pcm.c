#include "capture_pcm.h"
#include "capture.h"
#include "../../../core/mic_pcm.h"
#include "../../../core/noise_gate.h"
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

void capture_noise(bool on) {
#ifndef KOZA_USB_CAPTURE_TRACK
    gate_on = on;
    gate = (struct noise_gate){0};
    gate_ready = false;
#else
    (void)on;
#endif
}

bool capture_noise_on(void) {
#ifndef KOZA_USB_CAPTURE_TRACK
    return gate_on;
#else
    return false;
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
