// Only use Koza Duplex hardware PCM. No default devices, resampling or files.
#define _POSIX_C_SOURCE 200809L
#include <alloca.h>
#include <alsa/asoundlib.h>
#include <stdbool.h>
#include <stdint.h>
#include <time.h>
static bool matches(int card) {
    char path[96], line[256];
    snprintf(path, sizeof path, "/proc/asound/card%d/usbid", card);
    FILE *f = fopen(path, "r");
    if (!f)
        return false;
    bool ok = fgets(line, sizeof line, f) && !strcmp(line, "cafe:4b5c\n");
    fclose(f);
    if (!ok)
        return false;
    snprintf(path, sizeof path, "/proc/asound/card%d/stream0", card);
    f = fopen(path, "r");
    if (!f)
        return false;
    ok = fgets(line, sizeof line, f) && strstr(line, "Koza Duplex");
    fclose(f);
    return ok;
}

enum { RATE = 48000, BLOCK = 480 };
struct counter {
    unsigned frames, leading, errors, previous;
};

static void consume(struct counter *state, const int16_t *pcm, unsigned n) {
    for (unsigned i = 0; i < n; i++) {
        unsigned value = (uint16_t)pcm[i];
        if (!state->frames && !value) {
            ++state->leading;
            continue;
        }
        if (!value || value > 16384 || (state->frames && value != 1 + (state->previous & 16383)))
            ++state->errors;
        state->previous = value;
        ++state->frames;
    }
}

int main(int argc, char **argv) {
    struct counter state = {0};
    if (argc == 2 && !strcmp(argv[1], "--self-test")) {
        const int16_t data[] = {0, 0, 16383, 16384, 1, 2, 2, 4, 0};
        consume(&state, data, 4);
        consume(&state, data + 4, 2);
        if (state.frames != 4 || state.leading != 2 || state.errors)
            return 1;
        consume(&state, data + 6, 3);
        return state.errors != 3;
    }
    if (argc != 2 || !*argv[1] || strlen(argv[1]) > 3 ||
        strspn(argv[1], "0123456789") != strlen(argv[1]))
        return 2;
    int card = atoi(argv[1]);
    if (!matches(card))
        return 2;
    char name[32];
    snprintf(name, sizeof name, "hw:%d,0", card);
    snd_pcm_t *in = NULL;
    int rc = snd_pcm_open(&in, name, SND_PCM_STREAM_CAPTURE, SND_PCM_NONBLOCK);
    if (rc >= 0)
        rc = snd_pcm_nonblock(in, 0);
    if (rc >= 0)
        rc = snd_pcm_set_params(in, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 1, RATE,
                                0, 80000);
    if (rc >= 0)
        rc = snd_pcm_start(in);
    for (unsigned i = 0; rc >= 0 && i < 240 && state.frames < 2 * RATE; i++) {
        int16_t pcm[BLOCK];
        snd_pcm_sframes_t n = snd_pcm_readi(in, pcm, BLOCK);
        if (n <= 0) {
            rc = n ? (int)n : -EIO;
            break;
        }
        consume(&state, pcm, (unsigned)n);
    }
    if (in)
        snd_pcm_close(in);
    printf("capture frames=%u leading=%u errors=%u rc=%d\n", state.frames, state.leading,
           state.errors, rc);
    return rc < 0 || state.errors || state.frames < 2 * RATE;
}
