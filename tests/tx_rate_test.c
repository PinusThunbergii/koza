#include "tx_rate.h"
#include <assert.h>

static void tracking(int base, int bias) {
    const uint32_t unity = 0x40000000u;
    uint32_t initial = tx_rate_q30((uint32_t)base);
    uint32_t phase = initial, count = 0;
    uint64_t pending = 0;
    // Constant residual bias in words per second. Round down to whole words.
    for (uint32_t i = 1; i <= 20; i++) {
        pending += (uint64_t)(base + bias) * phase;
        count += (uint32_t)(pending / (20ull * unity));
        pending %= 20ull * unity;
        uint32_t goal = i * TX_INTERVAL_WORDS;
        assert(count >= goal - 6 && count <= goal + 6);
        phase = tx_track_q30(initial, count, goal);
        assert(phase);
    }
}

static void duplex(uint32_t base_hz, uint32_t initial) {
    uint64_t position = 0;
    uint32_t factor = 0;
    uint32_t next = 0;
    for (uint32_t ms = 0; ms < 60000; ++ms) {
        uint32_t consumed = (uint32_t)(position / (1000ull << 30));
        uint32_t frames = TX_HZ * ms / 1000;
        uint32_t lead = initial + frames - consumed;
        assert(lead >= TX_LEAD_MIN && lead <= TX_LEAD_MAX);
        if (frames >= next) {
            factor = tx_lead_q30(initial, lead);
            next += 1920;
        }
        assert(factor >= TX_MIN && factor <= TX_MAX);
        position += (uint64_t)factor * base_hz;
        if (ms > 10000)
            assert(consumed >= frames - 500 && consumed <= frames + 500);
    }
}

int main(void) {
    for (int bias = -100; bias <= 100; bias++) {
        tracking(93750, bias);
        tracking(96000, bias);
    }
    const uint32_t start = tx_rate_q30(93750);
    assert(!tx_track_q30(start, 4849, 4800));
    assert(!tx_track_q30(start, 4751, 4800));
    assert(!tx_track_q30(TX_MIN, 4801, 4800));
    assert(!tx_track_q30(TX_MAX, 4799, 4800));
    assert(!tx_track_q30(start, UINT32_MAX, 0));
    assert(tx_track_q30(start, 4800, 4800) == start);
    assert(tx_track_q30(start, 4848, 4800) < start);
    assert(tx_track_q30(start, 4752, 4800) > start);
    assert(!tx_rate_q30(0));
    assert(!tx_rate_q30(90999));
    assert(!tx_rate_q30(99001));
    assert(!tx_rate_q30(UINT32_MAX));
#ifdef KOZA_TX_44100
    assert(TX_HZ == 44100 && TX_INTERVAL_WORDS == 4410);
#else
    assert(TX_HZ == 48000 && tx_rate_q30(96000) == 0x40000000u);
#endif
    assert(!tx_lead_q30(2879, 3840) && !tx_lead_q30(4801, 3840));
    assert(!tx_lead_q30(3840, 2111) && !tx_lead_q30(3840, UINT32_MAX));
    assert(tx_lead_q30(3840, 3840) == start);
    assert(tx_lead_q30(3840, 2112) == tx_lead_q30(3840, 3264));
    assert(tx_lead_q30(3840, 5568) == tx_lead_q30(3840, 4416));
    for (uint32_t initial = 2880; initial <= 4800; initial += 960) {
        duplex(46000, initial);
        duplex(46875, initial);
        duplex(48000, initial);
    }
    uint32_t previous = UINT32_MAX;
    for (uint32_t words = 91000; words <= 99000; words++) {
        uint32_t ratio = tx_rate_q30(words);
        uint64_t reference = ((UINT64_C(2) * TX_HZ << 30) + words / 2u) / words;
        assert(ratio == reference);
        assert(ratio >= TX_MIN && ratio <= TX_MAX);
        assert(ratio < previous);
        previous = ratio;
    }
    return 0;
}
