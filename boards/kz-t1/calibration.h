#ifndef KOZA_T1_CALIBRATION_H
#define KOZA_T1_CALIBRATION_H
#include <stddef.h>
#include <stdint.h>

enum { T1_RECORD_BYTES = 40 };
enum t1_record_status {
    T1_RECORD_MATCH,
    T1_RECORD_SIZE,
    T1_RECORD_HEADER,
    T1_RECORD_VERSION,
    T1_RECORD_CRC
};

// AUDIO-09. Validate a caller-owned copy. A match says nothing about output safety.
enum t1_record_status t1_check_record(const uint8_t *record, size_t size);
#endif
