// Linux lab client for the temporary Koza RAM device. No kernel driver detach.
#define _POSIX_C_SOURCE 200809L
#include <fcntl.h>
#include <linux/usbdevice_fs.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

static unsigned le16(const uint8_t *p) {
    return p[0] | ((unsigned)p[1] << 8);
}

static int control(int fd, uint8_t type, uint8_t cmd, uint16_t value, uint8_t *data, uint16_t n) {
    struct usbdevfs_ctrltransfer x = {.bRequestType = type,
                                      .bRequest = cmd,
                                      .wValue = value,
                                      .wLength = n,
                                      .timeout = 200,
                                      .data = data};
    int result = ioctl(fd, USBDEVFS_CONTROL, &x);
    if (result < 0)
        perror("EP0");
    else if (result != n)
        fprintf(stderr, "Short transfer %d/%u\n", result, n);
    return result == n;
}

static const char *const actions[] = {"off", "blue", "green", NULL, "red", "next", "ignore"};
static int action(const char *name, unsigned limit) {
    for (unsigned i = 0; i <= limit; ++i)
        if (actions[i] && !strcmp(name, actions[i]))
            return (int)i;
    return -1;
}
static int rgb_status(int fd, unsigned map, int expected, unsigned *events) {
    uint8_t s[8];
    if (!control(fd, 0xc0, 0x55, 0, s, sizeof s))
        return 0;
    unsigned count = le16(s + 6);
    if (s[0] != 1 || s[1] > 4 || s[1] == 3 || s[2] != s[1] || s[3] > 3 || le16(s + 4) != map ||
        (expected >= 0 && s[1] != expected)) {
        fprintf(stderr, "Invalid RGB state color=%u gpio=%u map=%03x event=%u\n", s[1], s[2],
                le16(s + 4), s[3]);
        return 0;
    }
    if (expected >= 0 || *events != count) {
        printf("OBS color=%s gpio=%u map=%03x gesture=%u events=%u\n", actions[s[1]], s[2], map,
               s[3], count);
        fflush(stdout);
    }
    *events = count;
    return 1;
}

int main(int argc, char **argv) {
    int demo = argc == 3 && !strcmp(argv[2], "demo");
    int color = argc == 6 ? action(argv[2], 4) : 0;
    unsigned map = 0x666;
    if (argc == 6) {
        map = 0;
        for (unsigned i = 0; i < 3; ++i) {
            int code = action(argv[3 + i], 6);
            if (code < 0)
                return 2;
            map |= (unsigned)code << (4 * i);
        }
    }
    if ((argc != 2 && !demo && argc != 6) || color < 0) {
        fprintf(stderr, "Usage: eq_watch /dev/bus/usb/BBB/DDD [demo | COLOR TAP DOUBLE HOLD]\n");
        return 2;
    }
    int fd = open(argv[1], O_RDWR | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        perror("Open Koza RAM");
        return 1;
    }
    struct stat st;
    const uint8_t expected[] = {18, 1,   0,  2, 0, 0, 0, 64, 0xfe, 0xca, 0x5a, 0x4b,
                                0,  1,   0,  1, 0, 1, 9, 2,  18,   0,    1,    1,
                                0,  128, 50, 9, 4, 0, 0, 0,  255,  0,    0,    0};
    uint8_t descriptors[sizeof expected];
    if (fstat(fd, &st) || !S_ISCHR(st.st_mode) || major(st.st_rdev) != 189 ||
        read(fd, descriptors, sizeof descriptors) != sizeof descriptors ||
        memcmp(descriptors, expected, sizeof descriptors)) {
        fprintf(stderr, "Unexpected USB device\n");
        return 1;
    }
    unsigned events = 0;
    if (argc != 2) {
        if (!control(fd, 0x40, 0x54, (uint16_t)map, NULL, 0))
            return 1;
        const int colors[] = {1, 2, 4, 0};
        for (unsigned i = 0; i < (demo ? 4u : 1u); ++i) {
            int target = demo ? colors[i] : color;
            if (!control(fd, 0x40, 0x53, (uint16_t)target, NULL, 0))
                return 1;
            nanosleep(&(struct timespec){.tv_nsec = 10000000}, NULL);
            if (!rgb_status(fd, map, target, &events))
                return 1;
            if (demo && target)
                nanosleep(&(struct timespec){.tv_nsec = 700000000}, NULL);
        }
        if (demo) {
            puts("PASS RGB output and GPIO levels");
            return 0;
        }
    }
    unsigned last_ms = 0, last_flags = 4, presses = 0, total = 0;
    for (unsigned i = 0; i < 200; ++i) {
        const uint16_t tag = 0x4b00u + i / 50;
        if (!(i % 50) && !control(fd, 0x40, 0x51, tag, NULL, 0))
            return 1;
        uint8_t data[10];
        if (!control(fd, 0xc0, 0x52, 0, data, sizeof data))
            return 1;
        unsigned flags = data[1], count = le16(data + 4);
        unsigned ms = le16(data + 6) | (le16(data + 8) << 16);
        if (data[0] != 1 || flags > 3 || le16(data + 2) != tag || ms <= last_ms ||
            count < presses) {
            fprintf(stderr, "Invalid EQ snapshot\n");
            return 1;
        }
        if (flags != last_flags || presses != count || !(i % 50)) {
            printf("OBS ms=%u tag=%04x raw=%u pressed=%u count=%u\n", ms, tag, flags & 1,
                   flags >> 1, count);
            fflush(stdout);
        }
        if (argc == 6 && !rgb_status(fd, map, -1, &events))
            return 1;
        last_ms = ms;
        last_flags = flags;
        presses = count;
        ++total;
        if (ms >= 4750)
            break;
        nanosleep(&(struct timespec){.tv_nsec = 20000000}, NULL);
    }
    close(fd);
    if (total < 51)
        return 1;
    printf("PASS EQ reads=%u tags=%u presses=%u\n", total, (total + 49) / 50, presses);
    return 0;
}
