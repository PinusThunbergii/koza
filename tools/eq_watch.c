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

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "Usage: eq_watch /dev/bus/usb/BBB/DDD\n");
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
