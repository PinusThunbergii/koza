#include "muted.h"
#include "output.h"

static enum muted_request fail(struct muted_session *session) {
    for (unsigned i = 0; i < PCM_BLOCK; ++i)
        session->block[i] = (struct stereo){0};
    session->request = MUTED_ABORT;
    return session->request;
}

static bool silent(const struct muted_session *session) {
    for (unsigned i = 0; i < PCM_BLOCK; ++i)
        if (session->block[i].left || session->block[i].right)
            return false;
    return true;
}

enum muted_request muted_prepare(struct muted_session *session, struct pcm *stream) {
    if (session->request != MUTED_IDLE || !stream || stream->playback.count != PCM_BLOCK ||
        stream->playback.dropped || stream->playback.silent)
        return fail(session);
    struct output level = {0};
    size_t count = pcm_render(stream, session->block);
    if (!output_render(&level, session->block, count) || !silent(session))
        return fail(session);
    session->request = MUTED_POWER_UP;
    return session->request;
}

enum muted_request muted_advance(struct muted_session *session, enum muted_event event) {
    if (!silent(session))
        return fail(session);
    if (session->request == MUTED_POWER_UP && event == MUTED_POWER_READY)
        session->request = MUTED_SEND_ZERO;
    else if (session->request == MUTED_SEND_ZERO && event == MUTED_TX_DRAINED)
        session->request = MUTED_POWER_DOWN;
    else if (session->request == MUTED_POWER_DOWN && event == MUTED_POWER_OFF)
        session->request = MUTED_FINISHED;
    else
        return fail(session);
    return session->request;
}
