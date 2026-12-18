#include "monitor_delay.h"

void monitor_delay_marker(int8_t marker[DELAY_MARKER]) {
    static const int8_t pulse[8] = {0, 1, 2, 1, 0, -1, -2, -1};
    unsigned sequence = 1;
    for (unsigned i = 0; i < DELAY_CHIPS; i++) {
        int sign = sequence & 1 ? 1 : -1;
        for (unsigned j = 0; j < 8; j++)
            marker[i * 8 + j] = (int8_t)(sign * pulse[j]);
        sequence = (sequence >> 1) | (((sequence ^ (sequence >> 1)) & 1) << 6);
    }
}

// The marker sums to zero, so a constant offset cancels in every dot
// product. Sum of absolute weights is 1016. For 20-bit input the absolute
// correlation stays below 2^30, including at the edge of the ADC range.
static int32_t correlate(const int32_t *x, const int8_t *marker) {
    int32_t c = 0;
    for (unsigned i = 0; i < DELAY_MARKER; i++)
        c += x[i] * marker[i];
    return c;
}

static unsigned magnitude(int32_t c) {
    return (unsigned)(c < 0 ? -c : c);
}

static struct delay_peak locate(const int32_t *samples) {
    for (unsigned i = 0; i < DELAY_WINDOW; i++)
        if (samples[i] <= -524288 || samples[i] >= 524287)
            return (struct delay_peak){.status = DELAY_CLIPPED};

    int8_t marker[DELAY_MARKER];
    monitor_delay_marker(marker);
    int32_t best = 0;
    unsigned at = 0;
    for (unsigned lag = 0; lag <= DELAY_LEAD + DELAY_SEARCH; lag++) {
        int32_t c = correlate(samples + lag, marker);
        if (magnitude(c) > magnitude(best)) {
            best = c;
            at = lag;
        }
    }
    // Require an absolute normalized correlation of at least 1/3.
    // Subtract the DC component. Each chip contributes 12 units of energy.
    int64_t sum = 0, energy = 0;
    for (unsigned i = 0; i < DELAY_MARKER; i++) {
        int64_t x = samples[at + i];
        sum += x;
        energy += x * x;
    }
    energy -= sum * sum / DELAY_MARKER;
    if (!best || (int64_t)best * best < energy * (12 * DELAY_CHIPS) / 9)
        return (struct delay_peak){.status = DELAY_WEAK};
    if (at <= DELAY_LEAD || at == DELAY_LEAD + DELAY_SEARCH)
        return (struct delay_peak){.status = DELAY_RANGE};

    // Exclude the same chip's lobes. Rescan to avoid keeping a correlation
    // trace. A second arrival at least 2/3 as strong makes this ambiguous.
    for (unsigned lag = 0; lag <= DELAY_LEAD + DELAY_SEARCH; lag++) {
        unsigned distance = lag > at ? lag - at : at - lag;
        if (distance >= 8 && 3 * magnitude(correlate(samples + lag, marker)) >= 2 * magnitude(best))
            return (struct delay_peak){.status = DELAY_AMBIGUOUS};
    }
    return (struct delay_peak){.status = DELAY_OK, .frames = at - DELAY_LEAD, .inverted = best < 0};
}

struct delay_peak monitor_delay_measure(int32_t samples[DELAY_WINDOW]) {
    struct delay_peak result = locate(samples);
    volatile int32_t *wipe = samples;
    for (unsigned i = 0; i < DELAY_WINDOW; i++)
        wipe[i] = 0;
    return result;
}

unsigned monitor_delay_consensus(const struct delay_peak peaks[3]) {
    unsigned lo = DELAY_SEARCH, hi = 0, sum = 0;
    for (unsigned i = 0; i < 3; i++) {
        unsigned n = peaks[i].frames;
        if (peaks[i].status != DELAY_OK || !n || n >= DELAY_SEARCH ||
            peaks[i].inverted != peaks[0].inverted)
            return 0;
        if (n < lo)
            lo = n;
        if (n > hi)
            hi = n;
        sum += n;
    }
    return hi - lo <= 2 ? sum - lo - hi : 0;
}
