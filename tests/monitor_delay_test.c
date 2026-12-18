#include "monitor_delay.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static int8_t marker[DELAY_MARKER];
static int32_t rx[DELAY_WINDOW];

static void check_marker(void) {
    int energy = 0;
    int sum = 0;
    monitor_delay_marker(marker);
    for (unsigned i = 0; i < DELAY_MARKER; i++) {
        assert(marker[i] >= -2 && marker[i] <= 2);
        energy += marker[i] * marker[i];
        sum += marker[i];
    }
    assert(energy == 1524 && sum == 0);
    for (unsigned lag = 8; lag < DELAY_MARKER; lag++) {
        int side = 0;
        for (unsigned i = lag; i < DELAY_MARKER; i++)
            side += marker[i] * marker[i - lag];
        assert(side * 10 < energy && side * 10 > -energy);
    }
}

static void path(int delay, int amplitude) {
    for (int i = 0; i < DELAY_MARKER; i++)
        rx[DELAY_LEAD + delay + i] += amplitude * marker[i];
}

static struct delay_peak measure(enum delay_status expected) {
    struct delay_peak peak = monitor_delay_measure(rx);
    for (unsigned i = 0; i < DELAY_WINDOW; i++)
        assert(rx[i] == 0);
    assert(peak.status == expected);
    if (expected != DELAY_OK)
        assert(!peak.frames);
    return peak;
}

static void add_noise(void) {
    uint32_t seed = 42;
    for (unsigned i = 0; i < DELAY_WINDOW; i++) {
        seed = 1664525u * seed + 1013904223u;
        rx[i] += 8200 + (int)(seed >> 24) - 128;
    }
}

int main(void) {
    check_marker();
    const int lags[] = {1, 47, 48, 49, 95, 96, 177, 240, 431, 959};
    for (unsigned i = 0; i < sizeof lags / sizeof lags[0]; i++) {
        bool inverted = i % 2 != 0;
        add_noise();
        path(lags[i], inverted ? -84 : 84);
        struct delay_peak p = measure(DELAY_OK);
        assert(p.frames == (unsigned)lags[i] && p.inverted == inverted);
    }
    // A dominant arrival through a simple low-pass path and a weaker echo.
    path(161, 20);
    path(162, 40);
    path(163, 20);
    path(260, 15);
    assert(measure(DELAY_OK).frames == 162);
    measure(DELAY_WEAK);
    add_noise();
    measure(DELAY_WEAK);
    for (unsigned i = 0; i < DELAY_WINDOW; i++)
        rx[i] = 524286;
    measure(DELAY_WEAK);
    path(-12, 10);
    measure(DELAY_RANGE);
    path(0, 20);
    measure(DELAY_RANGE);
    path(960, 10);
    measure(DELAY_RANGE);
    path(180, 100);
    path(312, -92);
    measure(DELAY_AMBIGUOUS);
    path(150, 15);
    rx[DELAY_WINDOW - 1] = -524288;
    measure(DELAY_CLIPPED);
    rx[0] = 524287;
    measure(DELAY_CLIPPED);
    // Largest legal samples must keep the square of the correlation in range.
    path(239, -262143);
    assert(measure(DELAY_OK).frames == 239);
    struct delay_peak three[3];
    for (int i = 0; i < 3; i++) {
        path(162 - i, 60);
        three[i] = measure(DELAY_OK);
    }
    assert(monitor_delay_consensus(three) == 161);
    three[2].frames = 159;
    assert(!monitor_delay_consensus(three));
    three[2].frames = 160;
    three[2].inverted = true;
    assert(!monitor_delay_consensus(three));
    three[2].inverted = false;
    three[2].status = DELAY_WEAK;
    assert(!monitor_delay_consensus(three));
    puts("Delay estimate recovered 10 noisy lags, rejected ambiguous input and cleared RX");
}
