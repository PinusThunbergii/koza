#include "capture_pcm.h"
#include "capture.h"
#include "../../../core/mic_pcm.h"
#include "../../../core/noise_gate.h"
#include "../../../core/spectral_ns.h"
_Static_assert((unsigned)CAPTURE_WORDS == (unsigned)SNS_HOP,
               "one suppression block per capture block");
#include "rx_rate.h"
#include "../engine.h"

_Static_assert(CAPTURE_WORDS % CAPTURE_PACKET == 0, "Whole USB packets");

static uint32_t gain = MIC_PCM_PLAIN;
static bool held, gate_on, gate_ready;
static uint32_t noise_mode;
static bool noise_set; // noise_mode was chosen
static struct noise_gate gate;
static uint32_t gate_gain; // for the packet being sent, kept across retries
// Above this playback rate the USB interrupt takes up to three quarters of
// the core (T1, 2026-12-23) and the spectral suppression no longer fits
// beside it: the gate stands in while it lasts.
enum { SPECTRAL_MAX_PLAY_HZ = 192000 };
static bool shed;
// The stream started over, by cause (see capture_restarts in capture.h).
enum { OVERRUN, INVALID, STEP, NS_BEHIND, NS_RACE, CAUSES };
static uint8_t restarts[CAUSES];
// An overrun counts once the host takes a packet again: a host that stopped
// reading but has not yet closed the stream (after its client exits) loses
// nothing.
static bool overrun_pending;
static void restart(unsigned cause) {
    if (restarts[cause] < 255u)
        ++restarts[cause];
}
static uint32_t capped(unsigned cause, uint32_t max) {
    return restarts[cause] < max ? restarts[cause] : max;
}

uint32_t capture_restarts(void) {
    return capped(OVERRUN, 15) | capped(INVALID, 15) << 4 | capped(STEP, 15) << 8 |
           capped(NS_BEHIND, 3) << 12 | capped(NS_RACE, 3) << 14;
}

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

// Spectral suppression works whole capture blocks in the main loop, one
// step per poll, and writes each result back over the block it belongs to
// (the output lags its input by one block), so that the packets, the volume
// and the mute read it as they read the codec's words. Packets wait for
// blocks that are final; the capture backlog (CAPTURE_TARGET) leaves room.
// Outside the image (headset.lds .work): sns_init fills all of it.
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
        if (active - ns_next >= CAPTURE_SLOTS - 2) {
            restart(NS_BEHIND);
            return false;
        }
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
    // The DMA must not have come round to the slot of the block written back.
    if (capture_active_block() - (done - 1u) >= CAPTURE_SLOTS - 1) {
        restart(NS_RACE);
        return false;
    }
    if (done > ns_first) {
        volatile uint32_t *dst = capture_slot_rewrite((done - 1u) % CAPTURE_SLOTS);
        // Back to codec words: the plain level is the top 16 of 20 bits.
        for (unsigned i = 0; i < SNS_HOP; i++)
            dst[i] = (uint32_t)((int32_t)ns.out[i] * 16) & 0xfffffu;
    }
    ns_final = done;
    return true;
}

bool capture_noise(uint32_t mode) {
    if (mode >= CAPTURE_NOISE_MODES)
        return false;
    if (mode == CAPTURE_SPECTRAL && !ns_tables)
        return false;
    // The mode in force: nothing to restart, no gap in the recording.
    if (mode == noise_mode && noise_set)
        return true;
    noise_set = true;
    ns_on = mode == CAPTURE_SPECTRAL && !shed;
    if (ns_tables)
        ns_restart(0);
    noise_mode = mode;
    gate_on = mode == CAPTURE_GATE || (mode == CAPTURE_SPECTRAL && shed);
    gate = (struct noise_gate){0};
    gate_ready = false;
    return true;
}

uint32_t capture_noise_mode(void) {
    return noise_mode;
}

void capture_init(void) {
    // The FPU is on (fpu_enable, app/main.c).
    sns_init(&ns, 0.25f); // the floor of the gate, -12 dB
    ns_tables = true;
}

void capture_hold(bool hold) {
    held = hold;
}

void capture_poll(void) {
    static uint32_t stream, block;
    static unsigned offset;
    static uint32_t boundary;
    static bool primed;
    uint32_t id = capture_session();
    if (!id) {
        stream = 0;
        return;
    }
    // A change between suppression and its stand-in starts the stream over.
    const bool shed_now = noise_mode == CAPTURE_SPECTRAL && engine_rate() > SPECTRAL_MAX_PLAY_HZ;
    if (shed_now != shed) {
        shed = shed_now;
        ns_on = noise_mode == CAPTURE_SPECTRAL && !shed;
        gate_on = noise_mode == CAPTURE_GATE || shed;
        stream = 0;
        return;
    }
    uint32_t active = capture_active_block();
    if (active == UINT32_MAX) {
        if (stream)
            restart(INVALID);
        stream = 0;
        return;
    }
    if (stream != id || (active >= block && active - block >= CAPTURE_SLOTS)) {
        overrun_pending = stream == id;
        // Skip the partial block at open or overrun. Never replay stale data.
        stream = id;
        block = active + 1;
        offset = 0;
        gate = (struct noise_gate){0};
        gate_ready = false;
        ns_restart(block);
        boundary = active;
        primed = false;
        return;
    }
    // Sample once at each completed block, even when USB is backpressured.
    if (active != boundary && active >= block) {
        boundary = active;
        int32_t excess = 0;
        if (primed) {
            unsigned unread = (active - block) * CAPTURE_WORDS - offset;
            excess = (int32_t)(unread / CAPTURE_PACKET) - CAPTURE_TARGET;
        }
        if (!capture_set_step(rx_rate_q30(excess))) {
            restart(STEP);
            stream = 0;
            return;
        }
    }
    if (active <= block ||
        (!primed && (active - block < 2 || (active - block) * CAPTURE_MS < CAPTURE_TARGET)))
        return;
    if (ns_on) {
        if (!ns_work(active) || (ns_next + 1u < active && !ns_work(active))) {
            stream = 0; // fell behind (counted in ns_work): start over
            return;
        }
        if (block >= ns_final)
            return;
    }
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
    if (capture_active_block() != active) {
        return;
    }
    if (!capture_submit(pcm))
        return;
    if (overrun_pending) {
        overrun_pending = false;
        restart(OVERRUN);
    }
    primed = true;
    gate_ready = false;
    offset += CAPTURE_PACKET;
    if (offset == CAPTURE_WORDS) {
        offset = 0;
        ++block;
    }
}
