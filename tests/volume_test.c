#include "../core/volume.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    // The quiet bench value: 17 / 4096, about -48 dB.
    assert(volume_dac_word(32768, 17) == 0xfffefu);
    assert(volume_dac_word(32768, 4096) == 0xff000u); // 0 dB
    assert(volume_dac_word(32768, 258) == 0xffefeu);  // -24 dB ceiling
    assert(volume_dac_word(32768, 852) == 0xffcacu);  // the stock cap
    assert(volume_dac_word(32768, 1704) == 0xff958u); // 6 dB above it
    assert(volume_dac_word(16423, 258) == 0xfff7fu);  // 6 dB below it
    assert(volume_dac_word(0, 258) == 0);             // mute
    assert(volume_dac_word(33, 258) == 0);            // -60 dB rounds to silence
    assert(volume_dac_word(40000, 9000) == 0xff000u); // both clamp to 0 dB
    for (uint32_t q = 0; q <= 32768; q += 64) {
        uint32_t w = volume_dac_word(q, 258);
        assert(w == 0 || (w >= 0xffefeu && w <= 0xfffffu));
    }
    puts("PASS volume maps playback gain to the negated DAC word with a ceiling");
    return 0;
}
