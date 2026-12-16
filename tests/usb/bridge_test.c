// Exercise the real packet gate and PCM queue before the first MMIO poll.
#include "bridge.h"
#include <assert.h>
#include <stdio.h>

int main(int argc, char **argv) {
    assert(argc == 2);
    int16_t samples[96] = {0};
    uint16_t report[48] = {0};
    bridge_packet(samples);
    bridge_packet(samples);
    bridge_report(report);
    assert(report[0] == BRIDGE_SIGNATURE && report[1] == 0 && report[2] == 2 && report[3] == 2 &&
           !report[8]);
    bridge_packet(samples);
    unsigned expected;
    switch (argv[1][0]) {
    case 'n':
        samples[95] = 1;
        bridge_packet(samples);
        expected = 3;
        break;
    case 's':
        bridge_packet(NULL);
        expected = 17;
        break;
    case 'c':
        bridge_cancel();
        expected = 20;
        break;
    default:
        return 1;
    }
    bridge_poll();
    bridge_report(report);
    assert(report[1] == expected && report[2] == 3 && report[3] == 2 && !report[4] &&
           report[8] == 48);
    printf("PASS bridge stops before DMA on %s\n", argv[1]);
}
