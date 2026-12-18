#ifndef KOZA_RX_RATE_H
#define KOZA_RX_RATE_H
#include <stdint.h>

// Nominal source words per output sample. A larger step slows RX.
// Each correction unit corresponds to 48 unread words.
#ifdef KOZA_USB_44100
enum { RX_NOMINAL_Q30 = (46875ull * (1ull << 30) + 22050) / 44100 };
#else
enum { RX_NOMINAL_Q30 = 125 * (1 << 23) };
#endif
enum { RX_TRIM_PACKETS = 26 };

static inline uint32_t rx_rate_q30(int32_t excess_packets) {
    if (excess_packets > RX_TRIM_PACKETS)
        excess_packets = RX_TRIM_PACKETS;
    if (excess_packets < -RX_TRIM_PACKETS)
        excess_packets = -RX_TRIM_PACKETS;
    return (uint32_t)(RX_NOMINAL_Q30 + excess_packets * (48 << 15));
}
#endif
