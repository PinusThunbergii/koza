#ifndef KOZA_MUTED_H
#define KOZA_MUTED_H
#include "pcm.h"

// A single diagnostic session. There is no request to unmute or play user audio.
enum muted_request {
    MUTED_IDLE,
    MUTED_POWER_UP,
    MUTED_SEND_ZERO,
    MUTED_POWER_DOWN,
    MUTED_FINISHED,
    MUTED_ABORT
};

enum muted_event { MUTED_POWER_READY, MUTED_TX_DRAINED, MUTED_POWER_OFF, MUTED_FAILURE };

struct muted_session {
    enum muted_request request;
    struct stereo block[PCM_BLOCK];
};

// Start with zeroed state and one complete block in a fresh playback queue.
// The adapter owns deadlines, gate checks, FIFO access and cleanup on abort.
enum muted_request muted_prepare(struct muted_session *session, struct pcm *stream);
enum muted_request muted_advance(struct muted_session *session, enum muted_event event);
#endif
