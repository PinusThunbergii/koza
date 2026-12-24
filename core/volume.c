#include "volume.h"

_Static_assert(VOLUME_MAX < (1u << 19), "the gain fits the signed 20-bit word");

uint32_t volume_dac_word(uint32_t q15, uint32_t ceiling) {
    if (q15 > 32768u)
        q15 = 32768u;
    if (ceiling > VOLUME_MAX)
        ceiling = VOLUME_MAX;
    const uint32_t magnitude = (uint32_t)(((uint64_t)ceiling * q15 + 16384u) >> 15);
    return magnitude ? (0x100000u - magnitude) & 0xfffffu : 0u;
}
