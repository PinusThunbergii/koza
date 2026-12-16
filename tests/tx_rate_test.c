#include "tx_rate.h"
#include <assert.h>

static void tracking(int bias) {
    const uint32_t unity = 0x40000000u;
    uint32_t phase = unity, count = 0;
    uint64_t pending = 0;
    // Constant residual bias in words per second. Round down to whole words.
    for (uint32_t i = 1; i <= 20; i++) {
        pending += (uint64_t)(96000 + bias) * phase;
        count += (uint32_t)(pending / (20ull * unity));
        pending %= 20ull * unity;
        uint32_t goal = i * 4800;
        assert(count >= goal - 6 && count <= goal + 6);
        phase = tx_track_q30(unity, count, goal);
        assert(phase);
    }
}

int main(void) {
    for (int bias = -100; bias <= 100; bias++)
        tracking(bias);
    assert(!tx_track_q30(0x40000000u, 4849, 4800));
    assert(!tx_track_q30(0x40000000u, 4751, 4800));
    assert(!tx_track_q30(0x3e000000u, 4801, 4800));
    assert(!tx_track_q30(0x44000000u, 4799, 4800));
    assert(!tx_track_q30(0x40000000u, UINT32_MAX, 0));
    assert(tx_track_q30(0x40000000u, 4800, 4800) == 0x40000000u);
    assert(tx_track_q30(0x40000000u, 4848, 4800) < 0x40000000u);
    assert(tx_track_q30(0x40000000u, 4752, 4800) > 0x40000000u);
    assert(!tx_rate_q30(0));
    assert(!tx_rate_q30(90999));
    assert(!tx_rate_q30(99001));
    assert(!tx_rate_q30(UINT32_MAX));
    assert(tx_rate_q30(96000) == 0x40000000u);
    uint32_t previous = UINT32_MAX;
    for (uint32_t words = 91000; words <= 99000; words++) {
        uint32_t ratio = tx_rate_q30(words);
        uint64_t reference = ((UINT64_C(96000) << 30) + words / 2u) / words;
        assert(ratio == reference);
        assert(ratio >= 0x3e000000u && ratio <= 0x44000000u);
        assert(ratio < previous);
        previous = ratio;
    }
    return 0;
}
