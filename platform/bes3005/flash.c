#include "flash.h"
#include "flash_area.h"

// The switch and the slot marker only from a Koza the download loader
// started: the RAM build.
#ifdef KOZA_STANDALONE
#define BOOT_AREAS false
#else
#define BOOT_AREAS true
#endif
static bool writable(uint32_t offset, uint32_t length) {
    return flash_area_writable(flash_area_of(offset, length), BOOT_AREAS);
}

// Controller words (SDK reg_norflaship_v2.h).
#define REG(offset) (*(volatile uint32_t *)(0x40140000u + (offset)))
enum {
    COMMAND = 0x00, // command in bits 0-7, address in bits 8-31
    MODE = 0x04,
    TX = 0x08, // TX FIFO, written with byte stores
    STATUS = 0x0c,
    RX = 0x10,
    TIMING = 0x14,
    FIFO = 0x18,
};
// Fields; unsigned so that their complements are masks.
#define NEW_COMMAND (1u << 0) // MODE: a command with a TX block or RX
#define BLOCK_SHIFT 12u
#define BLOCK_MASK (0x1fffu << BLOCK_SHIFT)
#define CONTINUOUS (1u << 25)
#define RX_ENABLE (1u << 8) // COMMAND
#define RX_LENGTH_SHIFT 13u
#define BUSY (1u << 0) // STATUS
#define RX_COUNT_SHIFT 4u
#define TX_FREE_SHIFT 8u
#define LINES 0x70u        // TIMING: quad command, dual and quad data
#define CLEAR_TX (1u << 1) // FIFO
#define CLEAR_RX (1u << 0)
// SPI NOR commands, the same on the GigaDevice parts the SDK lists.
enum {
    WRITE_ENABLE = 0x06,
    WRITE_DISABLE = 0x04,
    PAGE_PROGRAM = 0x02,
    SECTOR_ERASE = 0x20,
    READ_STATUS = 0x05
};
enum { SPIN = 20000 }; // the controller finishes a command in microseconds

static bool idle(void) {
    for (unsigned i = 0; i < SPIN; i++)
        if (!(REG(STATUS) & BUSY))
            return true;
    return false;
}

static bool command(uint8_t code, uint32_t offset) {
    if (!idle())
        return false;
    REG(MODE) &= ~NEW_COMMAND;
    REG(COMMAND) = code | offset << 8;
    return idle();
}

bool flash_usable(uint32_t *mode, uint32_t *timing) {
    *mode = REG(MODE);
    *timing = REG(TIMING);
    return !(*mode & CONTINUOUS) && !(*timing & LINES);
}

static bool usable(void) {
    uint32_t mode, timing;
    return flash_usable(&mode, &timing);
}

// Write enable, then the latch must read set (status 0x02 with the write
// in progress bit clear), as the bench's flash writer checks on T1.
static bool write_enable(uint32_t offset) {
    return command(WRITE_ENABLE, offset) && (flash_status() & 3u) == 2u;
}

bool flash_erase(uint32_t offset) {
    return !(offset % FLASH_SECTOR) && writable(offset, FLASH_SECTOR) && usable() &&
           write_enable(offset) && command(SECTOR_ERASE, offset);
}

// The order the bench's writer uses on T1: write enable, clear the TX FIFO,
// the block size with no new-command bit, the data (16 bytes fill the FIFO),
// then the program command.
bool flash_program(uint32_t offset, const uint32_t *words, unsigned count) {
    const uint32_t bytes = 4u * count;
    if (!count || bytes > FLASH_FIFO || offset % 4u || !writable(offset, bytes) ||
        offset / FLASH_PAGE != (offset + bytes - 1u) / FLASH_PAGE || !usable() ||
        !write_enable(offset))
        return false;
    REG(FIFO) = CLEAR_TX;
    if (!idle())
        return false;
    REG(MODE) = (REG(MODE) & ~(BLOCK_MASK | NEW_COMMAND)) | bytes << BLOCK_SHIFT;
    const uint8_t *data = (const uint8_t *)words;
    // Byte stores: a word store would be one FIFO entry of the wrong size.
    volatile uint8_t *const tx = (volatile uint8_t *)(0x40140000u + TX);
    for (uint32_t i = 0; i < bytes; i++)
        *tx = data[i];
    if (!idle() || (REG(STATUS) >> TX_FREE_SHIFT & 0x1fu) != FLASH_FIFO - bytes) {
        REG(FIFO) = CLEAR_TX; // the data did not land in the FIFO
        (void)command(WRITE_DISABLE, 0);
        return false;
    }
    REG(COMMAND) = PAGE_PROGRAM | offset << 8;
    return idle();
}

uint8_t flash_status(void) {
    if (!idle())
        return 0xff;
    REG(FIFO) = CLEAR_TX | CLEAR_RX;
    if (!idle())
        return 0xff;
    REG(MODE) = (REG(MODE) & ~BLOCK_MASK) | NEW_COMMAND;
    REG(COMMAND) = READ_STATUS | RX_ENABLE | 1u << RX_LENGTH_SHIFT;
    unsigned spin = 0;
    while (!(REG(STATUS) >> RX_COUNT_SHIFT & 0xfu) && ++spin < SPIN)
        ;
    const uint8_t value = spin < SPIN ? (uint8_t)REG(RX) : 0xff;
    (void)idle();
    REG(MODE) &= ~NEW_COMMAND;
    return value;
}

bool flash_busy(void) {
    return flash_status() & 1u;
}
