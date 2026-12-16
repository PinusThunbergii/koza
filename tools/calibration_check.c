// Offline fixture. Only the envelope status is printed.
#include "calibration.h"
#include <stdio.h>
int main(int argc, char **argv) {
    if (argc != 2) {
        fputs("Usage: calibration_check record-or-archive\n", stderr);
        return 2;
    }
    FILE *file = fopen(argv[1], "rb");
    if (!file) {
        perror("input");
        return 2;
    }
    uint8_t record[T1_RECORD_BYTES];
    long size = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    long offset = size == 0x80000 ? 0x7d000 : 0;
    int ok = (size == 0x80000 || size == T1_RECORD_BYTES) && fseek(file, offset, SEEK_SET) == 0 &&
             fread(record, 1, sizeof record, file) == sizeof record;
    fclose(file);
    if (!ok) {
        fputs("Expected a 40-byte record or 512 KiB archive\n", stderr);
        return 2;
    }
    enum t1_record_status status = t1_check_record(record, sizeof record);
    const char *const result[] = {"T1 v3 envelope and CRC match", "invalid length",
                                  "unknown header", "unknown version", "CRC mismatch"};
    puts(result[status]);
    return status == T1_RECORD_MATCH ? 0 : 1;
}
