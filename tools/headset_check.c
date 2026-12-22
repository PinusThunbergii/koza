// Host check for koza-headset: stereo OUT and mono IN at once on hw PCM.
// Plays a 1 kHz digital sine at -12 dBFS and records the microphone. With the
// output gate closed nothing is audible. HEADSET_SECONDS sets the length. Prints the microphone
// level per 500 ms and the longest run of exact zeros, which marks a capture gap.
#define _POSIX_C_SOURCE 200809L
#include <alsa/asoundlib.h>
#include <errno.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <time.h>

enum { RATE = 48000, BLOCK = 480, PRIME = 1920, SECONDS = 12 };
enum { BIN = RATE / 2, SKIP = RATE / 2, AMPLITUDE = 8192 };
// The recorded frames: HEADSET_SECONDS (default SECONDS) at RATE.
static int window;
static int16_t *tx, *rx;

static bool buffers(void) {
    const char *seconds = getenv("HEADSET_SECONDS");
    const long s = seconds ? strtol(seconds, NULL, 10) : SECONDS;
    if (s < 1 || s > 7200)
        return false;
    window = (int)s * RATE;
    tx = calloc(2 * (size_t)(window + PRIME), sizeof *tx);
    rx = calloc((size_t)window, sizeof *rx);
    return tx && rx;
}

static bool matches(int card) {
    char path[96], line[256];
    snprintf(path, sizeof path, "/proc/asound/card%d/usbid", card);
    FILE *f = fopen(path, "r");
    if (!f)
        return false;
    bool ok = fgets(line, sizeof line, f) && !strcmp(line, "cafe:4b5c\n");
    fclose(f);
    return ok;
}

// Uniform white noise from a fixed xorshift32 seed, peak AMPLITUDE (-12 dBFS).
static void noise(void) {
    uint32_t r = 0x6b6f7a61u;
    for (int i = 0; i < window + PRIME; i++) {
        r ^= r << 13;
        r ^= r >> 17;
        r ^= r << 5;
        int16_t v = (int16_t)((int32_t)(r >> 16) % AMPLITUDE);
        tx[2 * i] = v;
        tx[2 * i + 1] = v;
    }
}

// HEADSET_TONE_S limits the tone to the first seconds, leaving silence after
// it, for a listener to speak over the sidetone. HEADSET_CLICK_MS replaces the
// tone with a 4-sample pulse at -6 dBFS every so many milliseconds, and
// HEADSET_NOISE with white noise, for measuring an acoustic echo path.
static void sine(void) {
    if (getenv("HEADSET_NOISE")) {
        noise();
        return;
    }
    const char *click = getenv("HEADSET_CLICK_MS");
    if (click && atoi(click) > 0) {
        const int period = atoi(click) * RATE / 1000;
        for (int i = 0; i < window + PRIME; i++) {
            int16_t v = i % period < 4 ? 16384 : 0;
            tx[2 * i] = v;
            tx[2 * i + 1] = v;
        }
        return;
    }
    const char *limit = getenv("HEADSET_TONE_S");
    const int frames = limit ? atoi(limit) * RATE : window + PRIME;
    for (int i = 0; i < window + PRIME; i++) {
        int16_t v =
            i >= frames
                ? 0
                : (int16_t)lrint(AMPLITUDE * sin(2 * 3.14159265358979323846 * 1000.0 * i / RATE));
        tx[2 * i] = v;
        tx[2 * i + 1] = v;
    }
}

// Longest run of exact zeros after the first SKIP frames, and where it ends.
static int zero_run(const int16_t *x, int n, int *end) {
    int best = 0, run = 0;
    *end = 0;
    for (int i = SKIP; i < n; i++) {
        run = x[i] ? 0 : run + 1;
        if (run > best) {
            best = run;
            *end = i;
        }
    }
    return best;
}

static int report(const int16_t *x, int n) {
    printf("MIC rms_pcm16");
    double low = 1e9, high = 0;
    for (int b = 0; b + BIN <= n; b += BIN) {
        double mean = 0, power = 0;
        for (int i = b; i < b + BIN; i++)
            mean += x[i];
        mean /= BIN;
        for (int i = b; i < b + BIN; i++)
            power += (x[i] - mean) * (x[i] - mean);
        double rms = sqrt(power / BIN);
        printf(" %.1f", rms);
        if (b >= SKIP) {
            low = rms < low ? rms : low;
            high = rms > high ? rms : high;
        }
    }
    int end;
    int zeros = zero_run(x, n, &end);
    printf("\nMIC min=%.1f max=%.1f longest_zero_run=%d frames ending at frame %d\n", low, high,
           zeros, end);
    // A live microphone at 0 dB ADC gain never reads digital silence for 1 ms.
    // Under noise suppression a quiet room rounds to exact zeros: then the
    // firmware's capture restart counter is the check (the bench reads it),
    // and HEADSET_SUPPRESSED leaves only the report here.
    if (getenv("HEADSET_SUPPRESSED"))
        return 0;
    return low >= 1.0 && zeros < 48 ? 0 : -EIO;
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

// Save the capture so far, also after a failure, for offline analysis.
// HEADSET_PLAYED saves the left playback channel the same way.
static void save(int frames) {
    const char *played = getenv("HEADSET_PLAYED");
    if (played && frames > 0) {
        FILE *f = fopen(played, "wb");
        int n = 0;
        for (int i = 0; f && i < frames + PRIME; i++)
            n += fwrite(&tx[2 * i], sizeof *tx, 1, f) == 1;
        if (!f || fclose(f) || n != frames + PRIME)
            fprintf(stderr, "OBS played signal not saved\n");
    }
    const char *raw = getenv("HEADSET_RAW");
    if (!raw || frames <= 0)
        return;
    FILE *f = fopen(raw, "wb");
    if (!f)
        return;
    size_t n = fwrite(rx, sizeof *rx, (size_t)frames, f);
    if (fclose(f) || n != (size_t)frames)
        fprintf(stderr, "OBS raw capture not saved\n");
}

static int exercise(snd_pcm_t *in, snd_pcm_t *out) {
    int err;
    if ((err = transfer(out, true, tx, PRIME)) < 0)
        return err;
    struct timespec start, end;
    clock_gettime(CLOCK_MONOTONIC, &start);
    if ((err = snd_pcm_start(in)) < 0)
        return err;
    for (int i = 0; i < window; i += BLOCK) {
        if ((err = transfer(in, false, rx + i, BLOCK)) < 0 ||
            (err = transfer(out, true, tx + 2 * (PRIME + i), BLOCK)) < 0) {
            fprintf(stderr, "OBS stopped at frame=%d: %s\n", i, snd_strerror(err));
            save(i);
            return err;
        }
    }
    clock_gettime(CLOCK_MONOTONIC, &end);
    double elapsed = (end.tv_sec - start.tv_sec) + (end.tv_nsec - start.tv_nsec) * 1e-9;
    printf("OBS window=%d elapsed=%.4f s\n", window, elapsed);
    save(window);
    if (elapsed < (double)window / RATE - 0.05 || elapsed > (double)window / RATE + 0.15)
        return -EIO;
    return report(rx, window);
}

// HEADSET_VOLUME_DB sets the card's playback volume in dB (0 = full) and
// unmutes it, through the first mixer element that has a playback volume.
static int set_volume(const char *card) {
    const char *db = getenv("HEADSET_VOLUME_DB");
    if (!db)
        return 0;
    snd_mixer_t *mixer = NULL;
    int err = snd_mixer_open(&mixer, 0);
    if (err >= 0)
        err = snd_mixer_attach(mixer, card);
    if (err >= 0)
        err = snd_mixer_selem_register(mixer, NULL, NULL);
    if (err >= 0)
        err = snd_mixer_load(mixer);
    snd_mixer_elem_t *elem = NULL;
    if (err >= 0)
        for (elem = snd_mixer_first_elem(mixer); elem && !snd_mixer_selem_has_playback_volume(elem);
             elem = snd_mixer_elem_next(elem)) {
        }
    if (err >= 0 && !elem)
        err = -ENOENT;
    if (err >= 0)
        err = snd_mixer_selem_set_playback_dB_all(elem, atol(db) * 100, 0);
    if (err >= 0 && snd_mixer_selem_has_playback_switch(elem))
        err = snd_mixer_selem_set_playback_switch_all(elem, 1);
    if (err >= 0)
        fprintf(stderr, "OBS volume %s dB on %s\n", db, snd_mixer_selem_get_name(elem));
    else
        fprintf(stderr, "OBS volume not set: %s\n", snd_strerror(err));
    if (mixer)
        snd_mixer_close(mixer);
    return err;
}

// The sound server probes a new card for a moment after it appears; a
// high-speed device appears early enough to meet that probe.
static int open_retry(snd_pcm_t **pcm, const char *name, snd_pcm_stream_t stream) {
    int err = -EBUSY;
    for (int i = 0; i < 30 && err == -EBUSY; ++i) {
        err = snd_pcm_open(pcm, name, stream, 0);
        if (err == -EBUSY)
            nanosleep(&(struct timespec){.tv_nsec = 100000000}, NULL);
    }
    return err;
}

int main(int argc, char **argv) {
    if (!buffers()) {
        fprintf(stderr, "HEADSET_SECONDS: 1 to 7200\n");
        return 2;
    }
    if (argc == 2 && !strcmp(argv[1], "--self-test")) {
        for (int i = 0; i < window; i++)
            rx[i] = (int16_t)(i % 7 - 3);
        if (report(rx, window))
            return 1;
        memset(rx + RATE, 0, 96 * sizeof *rx);
        if (!report(rx, window))
            return 1;
        puts("PASS headset checker rejects a capture gap");
        return 0;
    }
    int card;
    char extra;
    if (argc != 2 || sscanf(argv[1], "%3d%c", &card, &extra) != 1 || card < 0 || !matches(card)) {
        fprintf(stderr, "Expected the Koza ALSA card number\n");
        return 2;
    }
    char name[32];
    snprintf(name, sizeof name, "hw:%d", card);
    if (set_volume(name) < 0)
        return 1;
    // HEADSET_VOLUME_ONLY: set the volume and leave the card to other players.
    if (getenv("HEADSET_VOLUME_ONLY"))
        return 0;
    snprintf(name, sizeof name, "hw:%d,0", card);
    sine();
    snd_pcm_t *in = NULL, *out = NULL;
    int err = open_retry(&in, name, SND_PCM_STREAM_CAPTURE);
    if (err >= 0)
        err = open_retry(&out, name, SND_PCM_STREAM_PLAYBACK);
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
        fprintf(stderr, "ALSA headset check failed: %s\n", snd_strerror(err));
    else
        puts("PASS koza-headset stereo OUT and mono IN");
    return err < 0;
}
