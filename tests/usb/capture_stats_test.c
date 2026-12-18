#include "capture_stats.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    int16_t block[48] = {0};
    capture_stats_reset(1);
    capture_stats_packet(NULL);
    block[23] = 1;
    capture_stats_packet(block);
    capture_stats_packet(block);
    assert(!capture_stats.zero_runs);
    block[23] = 0;
    block[24] = 1;
    capture_stats_packet(block);
    assert(capture_stats.zero_runs == 1 && !capture_stats.zero_packets);
    capture_stats_packet(NULL);
    block[24] = 0;
    capture_stats_packet(block);
    capture_stats_packet(block);
    assert(capture_stats.zero_runs == 2 && capture_stats.zero_packets == 2);
    assert(capture_stats.packets == 7 && capture_stats.startup == 1 && capture_stats.starved == 1 &&
           capture_stats.supplied == 5);
    capture_stats_reset(2);
    assert(capture_stats.session == 2 && !capture_stats.packets && !capture_stats.supplied);
    capture_stats_packet(block);
    assert(capture_stats.zero_runs == 1 && !capture_stats.starved);
    puts("PASS startup, starvation, quiet PCM, cross-packet runs and reset");
}
