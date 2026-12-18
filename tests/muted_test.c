#include "muted.h"
#include <assert.h>

static void receive(struct pcm *stream, unsigned frames) {
    const uint8_t extremes[] = {0, 128, 255, 127};
    for (unsigned i = 0; i < frames; i++)
        assert(pcm_receive(stream, extremes, sizeof extremes));
}

static void check_abort(struct muted_session *s) {
    assert(s->request == MUTED_ABORT);
    for (unsigned i = 0; i < PCM_BLOCK; ++i)
        assert(!s->block[i].left && !s->block[i].right);
    assert(muted_advance(s, MUTED_POWER_READY) == MUTED_ABORT);
}

int main(void) {
    for (unsigned n = 0; n <= PCM_CAPACITY; ++n) {
        if (n == PCM_BLOCK)
            continue;
        struct pcm stream = {0};
        struct muted_session session = {0};
        receive(&stream, n);
        assert(muted_prepare(&session, &stream) == MUTED_ABORT);
        assert(stream.playback.count == n);
        check_abort(&session);
    }
    struct pcm stream = {0};
    receive(&stream, PCM_BLOCK);
    struct muted_session s = {0};
    for (unsigned i = 0; i < PCM_BLOCK; i++)
        s.block[i] = (struct stereo){1, -1};
    assert(muted_prepare(&s, &stream) == MUTED_POWER_UP);
    assert(!stream.playback.count);
    const enum muted_event sequence[] = {MUTED_POWER_READY, MUTED_TX_DRAINED, MUTED_POWER_OFF};
    const enum muted_request expected[] = {MUTED_SEND_ZERO, MUTED_POWER_DOWN, MUTED_FINISHED};
    for (unsigned step = 0; step < 3; step++) {
        for (unsigned i = 0; i < PCM_BLOCK; i++)
            assert(!s.block[i].left && !s.block[i].right);
        for (int e = MUTED_POWER_READY; e <= MUTED_FAILURE; e++) {
            if ((enum muted_event)e == sequence[step])
                continue;
            struct muted_session invalid = s;
            assert(muted_advance(&invalid, (enum muted_event)e) == MUTED_ABORT);
            check_abort(&invalid);
        }
        struct muted_session corrupt = s;
        corrupt.block[PCM_BLOCK - 1].right = 1;
        assert(muted_advance(&corrupt, sequence[step]) == MUTED_ABORT);
        check_abort(&corrupt);
        assert(muted_advance(&s, sequence[step]) == expected[step]);
    }
    receive(&stream, PCM_BLOCK);
    assert(muted_prepare(&s, &stream) == MUTED_ABORT);
    check_abort(&s);
    s = (struct muted_session){0};
    stream.playback.dropped = 1;
    assert(muted_prepare(&s, &stream) == MUTED_ABORT);
    check_abort(&s);
    return 0;
}
