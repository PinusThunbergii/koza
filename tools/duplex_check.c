// Only use Koza Duplex hardware PCM. No default devices, resampling or files.
#define _POSIX_C_SOURCE 200809L
#include <alloca.h>
#include <alsa/asoundlib.h>
#include <stdbool.h>
#include <stdint.h>
#include <time.h>

enum { RATE = 48000, BLOCK = 480, PRIME = 1920, LEAD = 2400, WINDOW = 57600 };
static int16_t tx[2 * (WINDOW + PRIME)], rx[WINDOW], expected[RATE];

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

static void pattern(void) {
    uint32_t seed = 0x12345678u;
    for (int i = 0; i < RATE; ++i) {
        for (int j = 0; j < 2; ++j) {
            seed = seed * 1664525u + 1013904223u;
            tx[2 * (LEAD + i) + j] = (int16_t)((int)(seed >> 22) - 512);
        }
        expected[i] = (int16_t)((tx[2 * (LEAD + i)] - tx[2 * (LEAD + i) + 1]) / 2);
    }
}

static int compare(bool report) {
    for (int pos = 0; pos <= WINDOW - RATE; ++pos) {
        if (memcmp(rx + pos, expected, 32 * sizeof(int16_t)))
            continue;
        unsigned bad = 0;
        for (int i = 0; i < RATE; ++i)
            if (rx[pos + i] != expected[i])
                ++bad;
        if (report)
            printf("OBS duplex offset=%d frames=%d mismatches=%u\n", pos, RATE, bad);
        return bad ? -EIO : 0;
    }
    unsigned nonzero = 0;
    for (int i = 0; i < WINDOW; ++i)
        nonzero += rx[i] != 0;
    if (report)
        fprintf(stderr, "OBS sync missing, nonzero=%u\n", nonzero);
    return -EIO;
}

static int transfer(snd_pcm_t *pcm, bool playback, int16_t *buf, int frames) {
    while (frames > 0) {
        snd_pcm_sframes_t n =
            playback ? snd_pcm_writei(pcm, buf, frames) : snd_pcm_readi(pcm, buf, frames);
        if (n <= 0)
            return n ? (int)n : -EIO;
        buf += n * (playback ? 2 : 1);
        frames -= (int)n;
    }
    return 0;
}

static int exercise(snd_pcm_t *in, snd_pcm_t *out) {
    int err;
    snd_pcm_sw_params_t *sw;
    snd_pcm_sw_params_alloca(&sw);
    snd_pcm_uframes_t size, period;
    if ((err = snd_pcm_get_params(out, &size, &period)) < 0)
        return err;
    if (size < PRIME + BLOCK)
        return -EINVAL;
    if ((err = snd_pcm_sw_params_current(out, sw)) < 0 ||
        (err = snd_pcm_sw_params_set_start_threshold(out, sw, size)) < 0 ||
        (err = snd_pcm_sw_params(out, sw)) < 0)
        return err;
    if ((err = transfer(out, true, tx, PRIME)) < 0)
        return err;
    struct timespec start, end;
    clock_gettime(CLOCK_MONOTONIC, &start);
    if ((err = snd_pcm_start(in)) < 0 || (err = snd_pcm_start(out)) < 0)
        return err;
    printf("OBS capture=%s playback=%s buffer=%lu period=%lu\n",
           snd_pcm_state_name(snd_pcm_state(in)), snd_pcm_state_name(snd_pcm_state(out)), size,
           period);
    for (int i = 0; i < WINDOW; i += BLOCK) {
        if ((err = transfer(in, false, rx + i, BLOCK)) < 0 ||
            (err = transfer(out, true, tx + 2 * (PRIME + i), BLOCK)) < 0) {
            fprintf(stderr, "OBS stopped at frame=%d\n", i);
            return err;
        }
    }
    clock_gettime(CLOCK_MONOTONIC, &end);
    double elapsed = (end.tv_sec - start.tv_sec) + (end.tv_nsec - start.tv_nsec) * 1e-9;
    printf("OBS window=%d elapsed=%.4f s\n", WINDOW, elapsed);
    return elapsed < 1.15 || elapsed > 1.35 ? -EIO : compare(true);
}

int main(int argc, char **argv) {
    if (argc == 2 && !strcmp(argv[1], "--self-test")) {
        pattern();
        memcpy(rx + LEAD, expected, sizeof expected);
        if (compare(false))
            return 1;
        memcpy(rx + LEAD + 480, rx + LEAD + 432, 48 * sizeof *rx);
        if (!compare(false))
            return 1;
        for (int i = 0; i < RATE; ++i)
            rx[LEAD + i] = -expected[i];
        if (!compare(false))
            return 1;
        puts("PASS duplex checker rejects duplicate packets and swapped channels");
        return 0;
    }
    int card;
    char extra;
    if (argc != 2 || sscanf(argv[1], "%3d%c", &card, &extra) != 1 || card < 0 || !matches(card)) {
        fprintf(stderr, "Expected Koza Duplex ALSA card number\n");
        return 2;
    }
    char name[32];
    snprintf(name, sizeof name, "hw:%d,0", card);
    pattern();
    snd_pcm_t *in = NULL, *out = NULL;
    int err = snd_pcm_open(&in, name, SND_PCM_STREAM_CAPTURE, SND_PCM_NONBLOCK);
    if (err >= 0)
        err = snd_pcm_open(&out, name, SND_PCM_STREAM_PLAYBACK, SND_PCM_NONBLOCK);
    if (err >= 0 && !matches(card))
        err = -ENODEV;
    if (err >= 0)
        err = snd_pcm_nonblock(in, 0);
    if (err >= 0)
        err = snd_pcm_nonblock(out, 0);
    if (err >= 0)
        err = snd_pcm_set_params(in, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 1, RATE,
                                 0, 80000);
    if (err >= 0)
        err = snd_pcm_set_params(out, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2, RATE,
                                 0, 80000);
    if (err >= 0)
        err = exercise(in, out);
    if (out) {
        snd_pcm_drop(out);
        snd_pcm_close(out);
    }
    if (in) {
        snd_pcm_drop(in);
        snd_pcm_close(in);
    }
    if (err < 0)
        fprintf(stderr, "ALSA duplex failed: %s\n", snd_strerror(err));
    else
        puts("PASS Koza Duplex stereo OUT and mono IN");
    return err < 0;
}
