#ifndef KOZA_VOLUME_H
#define KOZA_VOLUME_H
#include <stdint.h>

// Codec DAC digital gain word for a playback gain. q15 is the linear gain,
// 32768 = the ceiling, 0 = silence. ceiling is the gain magnitude at full
// volume, 4096 = 0 dB by the SDK, at most VOLUME_MAX. The word is signed
// 20-bit and negated, as the stock firmware writes it: 17 gives 0xfffef.
// Facts: docs/hardware.md.
enum { VOLUME_MAX = 211700 }; // chosen by ear on T1: +22 dB over the stock full volume
uint32_t volume_dac_word(uint32_t q15, uint32_t ceiling);
#endif
