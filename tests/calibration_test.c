#include "calibration.h"
#include <assert.h>

int main(void) {
    // Synthetic opaque bytes 0..27, CRC independently computed with zlib.
    uint8_t buffer[T1_RECORD_BYTES + 2] = {0, 0x80, 0xba, 0x20, 0, 0xa6, 0x22, 0x6d, 0x87, 3};
    uint8_t *record = buffer + 1;
    for (unsigned i = 12; i < T1_RECORD_BYTES; i++)
        record[i] = (uint8_t)(i - 12);
    assert(t1_check_record(record, T1_RECORD_BYTES) == T1_RECORD_MATCH);
    assert(t1_check_record(NULL, T1_RECORD_BYTES) == T1_RECORD_SIZE);
    assert(t1_check_record(record, T1_RECORD_BYTES + 1) == T1_RECORD_SIZE);
    for (unsigned i = 0; i < T1_RECORD_BYTES; i++) {
        assert(t1_check_record(record, i) == T1_RECORD_SIZE);
        for (unsigned bit = 0; bit < 8; bit++) {
            uint8_t mask = (uint8_t)(1u << bit);
            record[i] ^= mask;
            enum t1_record_status expected = T1_RECORD_CRC;
            if (i < 4)
                expected = T1_RECORD_HEADER;
            if (i >= 8 && i < 12)
                expected = T1_RECORD_VERSION;
            assert(t1_check_record(record, T1_RECORD_BYTES) == expected);
            record[i] ^= mask;
        }
    }
    return 0;
}
