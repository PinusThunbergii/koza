#include "calibration.h"

static uint32_t read_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

enum t1_record_status t1_check_record(const uint8_t *record, size_t size) {
    if (!record || size != T1_RECORD_BYTES)
        return T1_RECORD_SIZE;
    if (read_le32(record) != 0x0020ba80u)
        return T1_RECORD_HEADER;
    if (read_le32(record + 8) != 3)
        return T1_RECORD_VERSION;
    uint32_t crc = UINT32_MAX;
    for (size_t i = 8; i < size; i++) {
        crc ^= record[i];
        for (unsigned bit = 0; bit < 8; bit++)
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xedb88320u : 0u);
    }
    return ~crc == read_le32(record + 4) ? T1_RECORD_MATCH : T1_RECORD_CRC;
}
