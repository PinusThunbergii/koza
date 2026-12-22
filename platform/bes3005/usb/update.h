#ifndef KOZA_BES3005_UPDATE_H
#define KOZA_BES3005_UPDATE_H
// Flash updates over HID feature report 7 (tools/flash.py). The host sets a
// command, then reads the report until the command is done; one command at a
// time, each a few flash operations polled from the loop, so the audio keeps
// running. Writable areas: platform/bes3005/flash_area.h.
//
// Set, 63 bytes: [0] command, [1] tag (echoed back), [2..5] flash offset
// (little endian), [6] byte count, [8..55] data.
//   1 ERASE    the 4 KB sector at offset
//   2 PROGRAM  count bytes (a multiple of 4, at most 48, inside one 256-byte
//              page) from data, then read back
//   3 READ     count bytes (at most 48) into the reply
//   4 RESTART  end the session, then reset the chip: the normal start
//   5 LOADER   end the session, then reset the chip into the download loader
// The session ends as on any other request: audio, codec and pads are shut
// down first. A reset with the codec running left it in a state in which the
// next start's analog bring-up failed (T1, 2026-12-22).
// Get, 63 bytes: [0] state (0 ready, 1 busy, 2 failed), [1] tag, [2] command,
// [3] error, [4] flags (bit 0: the switch and the marker are writable, bit 1:
// started from flash), [5] protocol version, [8..55] the data read.
#include <stdbool.h>
#include <stdint.h>

enum {
    UPDATE_REPORT_ID = 7,
    UPDATE_REPORT_BYTES = 63,
    UPDATE_DATA = 8,
    UPDATE_DATA_BYTES = 48,
    UPDATE_PROTOCOL = 1,
};
enum update_command {
    UPDATE_ERASE = 1,
    UPDATE_PROGRAM = 2,
    UPDATE_READ = 3,
    UPDATE_RESTART = 4,
    UPDATE_LOADER = 5,
};
enum update_state { UPDATE_READY, UPDATE_BUSY, UPDATE_FAILED };
enum update_error {
    UPDATE_OK,
    UPDATE_BAD_ARGUMENT,
    UPDATE_NOT_WRITABLE,
    UPDATE_REFUSED, // the flash driver did not start the operation
    UPDATE_TIMEOUT,
    UPDATE_MISMATCH, // read back differs
};

void update_set(const uint8_t *buf, uint16_t length);
uint16_t update_get(uint8_t *buf, uint16_t length);
// One step of the current command; from the polling loop.
void update_poll(void);
// A command came in this session: the settings writer stays off the flash.
bool update_active(void);
// A command came in the last UPDATE_HOLD_MS: the session stays up for it,
// even one whose audio did not start.
enum { UPDATE_HOLD_MS = 5000 };
bool update_holding(void);
// RESTART or LOADER was asked: end the session, then call update_reset.
bool update_reset_asked(void);
__attribute__((noreturn)) void update_reset(void);
#endif
