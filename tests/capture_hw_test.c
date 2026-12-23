#include "capture.h"
#include "capture_pcm.h"
#include "rx_rate.h"
#include "../engine.h"
#include "check.h"
#include <stdio.h>

static uint32_t slots[CAPTURE_SLOTS][CAPTURE_WORDS];
static uint32_t session, active, packets, updates, step, last;
static bool ready, fail, race;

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
    CHECK(slot < CAPTURE_SLOTS && slot != active % CAPTURE_SLOTS);
    if (race) // the DMA moves on while the packet is read
        ++active;
    return slots[slot];
}
// The noise modes stay off here: nothing is written back.
volatile uint32_t *capture_slot_rewrite(unsigned slot) {
    (void)slot;
    CHECK(false);
    return NULL;
}
// The playback rate: the noise modes stay off here, so it does not matter.
uint32_t engine_rate(void) {
    return 48000;
}
bool capture_set_step(uint32_t value) {
    CHECK(last != active);
    last = active;
    updates++;
    step = value;
    return !fail;
}
bool capture_submit(const int16_t pcm[48]) {
    CHECK(ready && !fail);
    for (unsigned i = 0; i < CAPTURE_PACKET; ++i) {
        unsigned index = (packets * CAPTURE_PACKET + i) % CAPTURE_WORDS;
        CHECK_EQ(pcm[i], (int)index - 960);
    }
    ++packets;
    return true;
}

static void trial(unsigned hz) {
    ++session;
    packets = updates = last = 0;
    step = RX_NOMINAL_Q30;
    double words = 0;
    for (unsigned ms = 0; ms < 60000; ++ms) {
        active = (uint32_t)(words / CAPTURE_WORDS);
        ready = false;
        capture_poll();
        ready = true;
        unsigned before = packets;
        capture_poll();
        if (before)
            CHECK_EQ(packets, before + 1);
        words += (double)hz * (1u << 30) / step / 1000;
    }
    CHECK(updates == active && !capture_restarts());
    CHECK(packets > 59850);
    if (hz != 46875)
        CHECK_EQ((hz > 46875), (step > RX_NOMINAL_Q30));
    printf("PASS hardware RX model %u Hz, %u packets, %u boundaries\n", hz, packets, updates);
}
// Polls until nothing more is sent; returns the packets sent.
static unsigned drain(void) {
    const unsigned before = packets;
    for (unsigned i = 0; i < 4 * CAPTURE_WORDS / CAPTURE_PACKET + 4; ++i)
        capture_poll();
    return packets - before;
}

// Overrun, an invalid block and a packet read while the DMA moved on, as
// capture_restarts reports them.
static void edges(void) {
    ++session;
    packets = 0;
    last = UINT32_MAX;
    ready = true;
    active = 0;
    capture_poll(); // open: the partial block is skipped
    active = 5;     // four complete blocks: the backlog target
    CHECK_EQ(drain(), 4 * CAPTURE_WORDS / CAPTURE_PACKET);
    // A whole ring behind: start over at the next block. The overrun counts
    // once the same stream sends again.
    active += CAPTURE_SLOTS;
    capture_poll();
    CHECK_EQ(capture_restarts(), 0);
    active += 5;
    CHECK_EQ(drain(), 4 * CAPTURE_WORDS / CAPTURE_PACKET);
    CHECK_EQ(capture_restarts(), 1);
    // The DMA moved on while the packet was read: nothing sent, sent next time.
    ++active;
    race = true;
    capture_poll();
    race = false;
    CHECK_EQ(packets, 8 * CAPTURE_WORDS / CAPTURE_PACKET);
    CHECK(drain() > 0);
    CHECK_EQ(capture_restarts(), 1);
    // A stopped chain ends the stream and counts once.
    active = UINT32_MAX;
    capture_poll();
    capture_poll();
    CHECK_EQ(capture_restarts(), 0x11);
    puts("PASS overrun, invalid block and DMA race, as capture_restarts reports them");
}

int main(void) {
    for (unsigned i = 0; i < CAPTURE_SLOTS; ++i)
        for (unsigned j = 0; j < CAPTURE_WORDS; ++j)
            slots[i][j] = ((j - 960u) << 4) & 0xfffffu;
    CHECK_EQ(rx_rate_q30(INT32_MIN), rx_rate_q30(-26));
    CHECK_EQ(rx_rate_q30(INT32_MAX), rx_rate_q30(26));
    trial(46000);
    trial(46848);
    trial(46875);
    trial(48000);
    edges();
    ++session;
    active = 0;
    capture_poll();
    fail = true;
    active = 3;
    unsigned before = packets;
    capture_poll();
    CHECK(before == packets && step == RX_NOMINAL_Q30);
    CHECK_EQ(capture_restarts(), 0x111); // the failed rate update
    puts("PASS a failed rate update stops the stream");
}
