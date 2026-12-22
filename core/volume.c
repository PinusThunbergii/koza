#include "volume.h"

uint32_t volume_dac_word(uint32_t q15, uint32_t ceiling) {
    if (q15 > 32768u)
        q15 = 32768u;
    if (ceiling > 4096u)
        ceiling = 4096u;
    const uint32_t magnitude = (ceiling * q15 + 16384u) >> 15;
    return magnitude ? (0x100000u - magnitude) & 0xfffffu : 0u;
}
