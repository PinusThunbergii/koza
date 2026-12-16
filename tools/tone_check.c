// Linux test for Koza Tone only. Never select a default input or save PCM.
#define _POSIX_C_SOURCE 200809L
#include <alsa/asoundlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <time.h>

static bool matches(int card) {
    char path[96], line[256];
    snprintf(path, sizeof path, "/proc/asound/card%d/usbid", card);
    FILE *file = fopen(path, "r");
    if (!file)
        return false;
    bool ok = fgets(line, sizeof line, file) && !strcmp(line, "cafe:4b5b\n");
    fclose(file);
    if (!ok)
        return false;
    snprintf(path, sizeof path, "/proc/asound/card%d/stream0", card);
    file = fopen(path, "r");
    if (!file)
        return false;
    ok = fgets(line, sizeof line, file) && strstr(line, "Koza Tone");
    fclose(file);
    return ok;
}

static int verify(snd_pcm_t *pcm) {
    int rc = snd_pcm_set_params(pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 1, 48000,
                                0, 80000);
    fprintf(stderr, "OBS ALSA setup rc=%d state=%s\n", rc, snd_pcm_state_name(snd_pcm_state(pcm)));
    if (rc < 0)
        return rc;
    unsigned bad = 0;
    struct timespec start, end;
    clock_gettime(CLOCK_MONOTONIC, &start);
    rc = snd_pcm_start(pcm);
    fprintf(stderr, "OBS ALSA start rc=%d state=%s\n", rc, snd_pcm_state_name(snd_pcm_state(pcm)));
    if (rc < 0)
        return rc;
    for (unsigned frames = 0; frames < 48000;) {
        int16_t samples[480];
        unsigned n = 48000 - frames;
        snd_pcm_sframes_t got = snd_pcm_readi(pcm, samples, n < 480 ? n : 480);
        if (got <= 0 || !frames)
            fprintf(stderr, "OBS ALSA read=%ld frames=%u state=%s\n", (long)got, frames,
                    snd_pcm_state_name(snd_pcm_state(pcm)));
        if (got <= 0)
            return got < 0 ? (int)got : -EIO;
        for (int i = 0; i < got; ++i) {
            const int phase = (int)(frames++ % 48);
            if (samples[i] != 128 * (phase <= 24 ? phase - 12 : 36 - phase))
                ++bad;
        }
    }
    clock_gettime(CLOCK_MONOTONIC, &end);
    double elapsed = (end.tv_sec - start.tv_sec) + (end.tv_nsec - start.tv_nsec) * 1e-9;
    printf("OBS ALSA frames=48000 mismatches=%u elapsed=%.4f s\n", bad, elapsed);
    if (bad || elapsed < 0.95 || elapsed > 1.15)
        return -EIO;
    puts("PASS Koza Tone 48 kHz mono S16_LE");
    return 0;
}

int main(int argc, char **argv) {
    int card;
    char extra;
    if (argc != 2 || sscanf(argv[1], "%3d%c", &card, &extra) != 1 || card < 0 || !matches(card)) {
        fprintf(stderr, "Expected Koza Tone ALSA card number\n");
        return 2;
    }
    char name[32];
    snprintf(name, sizeof name, "hw:%d,0", card);
    snd_pcm_t *pcm;
    int rc = snd_pcm_open(&pcm, name, SND_PCM_STREAM_CAPTURE, SND_PCM_NONBLOCK);
    fprintf(stderr, "OBS ALSA open=%d\n", rc);
    if (rc >= 0) {
        rc = snd_pcm_nonblock(pcm, 0);
        if (rc >= 0)
            rc = matches(card) ? verify(pcm) : -ENODEV;
        snd_pcm_close(pcm);
    }
    if (rc < 0)
        fprintf(stderr, "ALSA check failed: %s\n", snd_strerror(rc));
    return rc < 0;
}
