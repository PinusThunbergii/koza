#include "capture.h"
#include "capture_pcm.h"
#include "capture_stats.h"
#include "rx_rate.h"
#include <assert.h>
#include <stdio.h>

static uint32_t slots[CAPTURE_SLOTS][CAPTURE_WORDS];
static uint32_t session, active, packets, updates, step, last;
static bool ready, fail;

uint32_t capture_session(void) {
    return session;
}
bool capture_ready(void) {
    return ready;
}
uint32_t capture_active_block(void) {
    return active;
}
const volatile uint32_t *capture_slot(unsigned slot) {
    assert(slot < CAPTURE_SLOTS && slot != active % CAPTURE_SLOTS);
    return slots[slot];
}
bool capture_set_step(uint32_t value) {
    assert(last != active);
    last = active;
    updates++;
    step = value;
    return !fail;
}
bool capture_submit(const int16_t pcm[48]) {
    assert(ready && !fail);
    for (unsigned i = 0; i < CAPTURE_PACKET; ++i) {
        unsigned index = (packets * CAPTURE_PACKET + i) % CAPTURE_WORDS;
        assert(pcm[i] == (int)index - 960);
    }
    ++packets;
    return true;
}

static void trial(unsigned hz) {
    ++session;
    capture_stats_reset(session);
    packets = updates = last = 0;
    step = RX_NOMINAL_Q30;
    double words = 0;
#ifdef KOZA_USB_44100
    unsigned queued = 0, consumed = 0;
    bool playing = false;
#endif
    for (unsigned ms = 0; ms < 60000; ++ms) {
        active = (uint32_t)(words / CAPTURE_WORDS);
        ready = false;
        capture_poll();
#ifdef KOZA_USB_44100
        ready = queued <= 96;
        unsigned before = packets;
        capture_poll();
        queued += (packets - before) * CAPTURE_PACKET;
        unsigned frames = 44 + (ms % 10 == 9);
        if (playing || queued >= 88) {
            playing = true;
            assert(queued >= frames);
            queued -= frames;
            consumed += frames;
        }
#else
        ready = true;
        unsigned before = packets;
        capture_poll();
        if (before)
            assert(packets == before + 1);
#endif
        words += (double)hz * (1u << 30) / step / 1000;
    }
    assert(updates == active && !capture_stats.overruns);
#ifdef KOZA_USB_44100
    assert(consumed > 44100 * 60 - 7000 && consumed + queued == packets * CAPTURE_PACKET);
    printf("PASS hardware RX model %u Hz to 44100, %u consumed, %u queued\n", hz, consumed, queued);
#else
    assert(packets > 59850);
    if (hz != 46875)
        assert((hz > 46875) == (step > RX_NOMINAL_Q30));
    printf("PASS hardware RX model %u Hz, %u packets, %u boundaries\n", hz, packets, updates);
#endif
}
int main(void) {
    for (unsigned i = 0; i < CAPTURE_SLOTS; ++i)
        for (unsigned j = 0; j < CAPTURE_WORDS; ++j)
            slots[i][j] = ((j - 960u) << 4) & 0xfffffu;
    assert(rx_rate_q30(INT32_MIN) == rx_rate_q30(-26));
    assert(rx_rate_q30(INT32_MAX) == rx_rate_q30(26));
    trial(46000);
    trial(46848);
    trial(46875);
    trial(48000);
    ++session;
    active = 0;
    capture_poll();
    fail = true;
    active = 3;
    unsigned before = packets;
    capture_poll();
    assert(before == packets && step == RX_NOMINAL_Q30);
}
