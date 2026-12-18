#include "continuity.h"
#include <assert.h>

static void send_frame(struct continuity *s, uint32_t n) {
    int low = (int)(n & 16383u);
    int code = (int)((n >> 14) ^ (n & 8191u));
    continuity_sample(s, (int16_t)(low - 8192), (int16_t)(2 * code - 8191));
}
int main(void) {
    struct continuity s = {0};
    continuity_sample(&s, 0, 0);
    for (uint32_t i = 0; i < 86400000u; ++i)
        send_frame(&s, i);
    continuity_sample(&s, 0, 0);
    assert(s.frames == 86400000u && s.next == s.frames && !s.errors && s.padding == 1);
    send_frame(&s, s.next);
    assert(s.errors == 1 && s.silence == 1 && !s.padding);
    s = (struct continuity){0};
    send_frame(&s, 0);
    send_frame(&s, 1025);
    send_frame(&s, 1026);
    assert(s.errors == 1 && s.first_expected == 1 && s.first_seen == 1025);
    send_frame(&s, 1026);
    assert(s.errors == 2 && s.first_seen == 1025 && s.next == 1027);
    continuity_sample(&s, 8192, 1);
    continuity_sample(&s, 0, 2);
    continuity_sample(&s, 0, INT16_MIN);
    assert(s.errors == 5);
    s = (struct continuity){0};
    send_frame(&s, 1);
    assert(s.errors == 1 && !s.first_expected && s.first_seen == 1);
    return 0;
}
