#include "../core/volume.h"
#include "check.h"
#include <stdio.h>

int main(void) {
    // The quiet bench value: 17 / 4096, about -48 dB.
    CHECK_EQ(volume_dac_word(32768, 17), 0xfffefu);
    CHECK_EQ(volume_dac_word(32768, 4096), 0xff000u);   // 0 dB
    CHECK_EQ(volume_dac_word(32768, 258), 0xffefeu);    // -24 dB ceiling
    CHECK_EQ(volume_dac_word(32768, 852), 0xffcacu);    // the stock cap
    CHECK_EQ(volume_dac_word(32768, 1704), 0xff958u);   // 6 dB above it
    CHECK_EQ(volume_dac_word(16423, 258), 0xfff7fu);    // 6 dB below it
    CHECK_EQ(volume_dac_word(0, 258), 0);               // mute
    CHECK_EQ(volume_dac_word(33, 258), 0);              // -60 dB rounds to silence
    CHECK_EQ(volume_dac_word(32768, 16100), 0xfc11cu);  // the stock full volume
    CHECK_EQ(volume_dac_word(32768, 211700), 0xcc50cu); // the ceiling, VOLUME_MAX
    CHECK_EQ(volume_dac_word(40000, 300000), 0xcc50cu); // both clamp to it
    for (uint32_t q = 0; q <= 32768; q += 64) {
        uint32_t w = volume_dac_word(q, 258);
        CHECK(w == 0 || (w >= 0xffefeu && w <= 0xfffffu));
    }
    puts("PASS volume maps playback gain to the negated DAC word with a ceiling");
    return 0;
}
