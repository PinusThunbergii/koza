// Flash updates over HID feature report 7: update.h.
#include "update.h"
#include "../boot/boot.h"
#include "../flash.h"
#include "../flash_area.h"
#include "headset.h"
#include "port.h"
#include <string.h>

#ifdef KOZA_STANDALONE
enum { BOOT_AREAS = 0, FLAGS = 2 };
#else
enum { BOOT_AREAS = 1, FLAGS = 1 };
#endif
// A 4 KB erase takes tens of milliseconds, a 16-byte program well under one.
// The reset waits for the status stage of the control transfer that asked.
// Reads go through the uncached alias, a few microseconds a word: checking a
// whole erased sector in one loop pass stopped the audio DMA chains on T1, so
// it is checked VERIFY_WORDS at a time.
enum {
    ERASE_MS = 1000,
    PROGRAM_MS = 50,
    RESET_MS = 50,
    VERIFY_WORDS = 16,
    FORCE_USB_DOWNLOAD = 1u << 7
};

static struct {
    uint8_t state, tag, command, error, count, done, reset;
    bool started, active;
    uint16_t checked; // erased words read back so far
    uint32_t offset, since, last;
    uint32_t data[UPDATE_DATA_BYTES / 4];
} u;

bool update_active(void) {
    return u.active;
}

bool update_holding(void) {
    return u.active && port_ms() - u.last < UPDATE_HOLD_MS;
}

bool update_reset_asked(void) {
    return u.reset != 0;
}

void update_reset(void) {
    port_connect(false);
    if (u.reset == UPDATE_LOADER)
        boot_mode_change(FORCE_USB_DOWNLOAD, 0);
    chip_reset();
}

static uint32_t word_at(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static bool arguments(void) {
    switch (u.command) {
    case UPDATE_ERASE:
        return !(u.offset % FLASH_SECTOR);
    case UPDATE_PROGRAM:
        return u.count && !(u.count % 4u) && u.count <= UPDATE_DATA_BYTES && !(u.offset % 4u) &&
               u.offset / FLASH_PAGE == (u.offset + u.count - 1u) / FLASH_PAGE;
    case UPDATE_READ:
        return u.count && !(u.count % 4u) && u.count <= UPDATE_DATA_BYTES && !(u.offset % 4u) &&
               u.offset < MEM_FLASH_SIZE && u.count <= MEM_FLASH_SIZE - u.offset;
    case UPDATE_RESTART:
    case UPDATE_LOADER:
        return true;
    default:
        return false;
    }
}

static bool writable(void) {
    if (u.command != UPDATE_ERASE && u.command != UPDATE_PROGRAM)
        return true;
    const enum flash_area area =
        flash_area_of(u.offset, u.command == UPDATE_ERASE ? FLASH_SECTOR : u.count);
    // The settings sector belongs to the settings writer.
    return area != FLASH_AREA_SETTINGS && flash_area_writable(area, BOOT_AREAS);
}

static void finish(enum update_error error) {
    u.error = (uint8_t)error;
    u.state = error ? UPDATE_FAILED : UPDATE_READY;
}

void update_set(const uint8_t *buf, uint16_t length) {
    // One command at a time: a command while one runs is dropped, and the
    // host, which waits for its tag, sees that.
    if (length < UPDATE_DATA + UPDATE_DATA_BYTES || u.state == UPDATE_BUSY)
        return;
    u.active = true;
    u.command = buf[0];
    u.tag = buf[1];
    u.offset = word_at(buf + 2);
    u.count = buf[6];
    u.done = 0;
    u.checked = 0;
    u.started = false;
    u.since = u.last = port_ms();
    memcpy(u.data, buf + UPDATE_DATA, UPDATE_DATA_BYTES);
    u.state = UPDATE_BUSY;
    if (!arguments())
        finish(UPDATE_BAD_ARGUMENT);
    else if (!writable())
        finish(UPDATE_NOT_WRITABLE);
}

uint16_t update_get(uint8_t *buf, uint16_t length) {
    if (length < UPDATE_DATA + UPDATE_DATA_BYTES)
        return 0;
    memset(buf, 0, length < UPDATE_REPORT_BYTES ? length : UPDATE_REPORT_BYTES);
    buf[0] = u.state;
    buf[1] = u.tag;
    buf[2] = u.command;
    buf[3] = u.error;
    buf[4] = FLAGS;
    buf[5] = UPDATE_PROTOCOL;
    if (u.command == UPDATE_READ && u.state == UPDATE_READY)
        memcpy(buf + UPDATE_DATA, u.data, u.count);
    return length < UPDATE_REPORT_BYTES ? length : UPDATE_REPORT_BYTES;
}

static bool same(uint32_t offset, const uint32_t *want, unsigned words) {
    const volatile uint32_t *got = FLASH_UNCACHED(offset);
    for (unsigned i = 0; i < words; i++)
        if (got[i] != (want ? want[i] : 0xffffffffu))
            return false;
    return true;
}

static void erase_step(uint32_t now) {
    if (!u.started) {
        u.started = true;
        if (!flash_erase(u.offset))
            finish(UPDATE_REFUSED);
        return;
    }
    if (u.checked == 0 && flash_busy()) {
        if (now - u.since > ERASE_MS)
            finish(UPDATE_TIMEOUT);
        return;
    }
    if (!same(u.offset + 4u * u.checked, 0, VERIFY_WORDS)) {
        finish(UPDATE_MISMATCH);
        return;
    }
    u.checked = (uint16_t)(u.checked + VERIFY_WORDS);
    if (u.checked >= FLASH_SECTOR / 4)
        finish(UPDATE_OK);
}

static void program_step(uint32_t now) {
    if (flash_busy()) {
        if (now - u.since > PROGRAM_MS)
            finish(UPDATE_TIMEOUT);
        return;
    }
    if (u.done < u.count) {
        const unsigned left = (unsigned)u.count - u.done;
        const unsigned bytes = left < FLASH_FIFO ? left : FLASH_FIFO;
        if (!flash_program(u.offset + u.done, u.data + u.done / 4u, bytes / 4u)) {
            finish(UPDATE_REFUSED);
            return;
        }
        u.done = (uint8_t)(u.done + bytes);
        u.since = now;
        return;
    }
    finish(same(u.offset, u.data, u.count / 4u) ? UPDATE_OK : UPDATE_MISMATCH);
}

void update_poll(void) {
    if (u.state != UPDATE_BUSY)
        return;
    const uint32_t now = port_ms();
    // Wait for a settings record in flight, and for a flash still busy.
    if (!u.started && u.command != UPDATE_RESTART && u.command != UPDATE_LOADER &&
        (!headset_flash_idle() || flash_busy())) {
        if (now - u.since > ERASE_MS)
            finish(UPDATE_TIMEOUT);
        return;
    }
    switch (u.command) {
    case UPDATE_ERASE:
        erase_step(now);
        return;
    case UPDATE_PROGRAM:
        u.started = true;
        program_step(now);
        return;
    case UPDATE_READ: {
        const volatile uint32_t *from = FLASH_UNCACHED(u.offset);
        for (unsigned i = 0; i < u.count / 4u; i++)
            u.data[i] = from[i];
        finish(UPDATE_OK);
        return;
    }
    case UPDATE_RESTART:
    case UPDATE_LOADER:
        // Let the status stage of the request finish, then end the session.
        if (now - u.since < RESET_MS)
            return;
        u.reset = u.command;
        finish(UPDATE_OK);
        return;
    default:
        finish(UPDATE_BAD_ARGUMENT);
    }
}
