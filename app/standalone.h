#ifndef KOZA_APP_STANDALONE_H
#define KOZA_APP_STANDALONE_H
// The start from flash (docs/standalone-boot.md): the flash switch in slot B
// copies the image to RAM, arms the watchdog and sets the attempt bit, then
// jumps to koza_usb_main. In other builds every call here does nothing.
#include <stdbool.h>
#include <stdint.h>

#ifdef KOZA_STANDALONE
// At entry: the RAM test build arms what the switch would; then the trail
// snapshot and the cold start of clocks, PHY and analog.
void standalone_begin(void);
// The start-up stage reached, for the trail the bench reads after a failure.
void standalone_stage(uint32_t n);
// Every loop: feed the watchdog, and clear the attempt bit once the session
// is healthy. audio: the engine runs; began: when the session started (ms).
void standalone_tick(uint32_t began, bool audio);
// The session ended on a fault or on request: save the report to the trail
// and reset into the stock firmware.
__attribute__((noreturn)) void standalone_end(void);
#else
static inline void standalone_begin(void) {
}
static inline void standalone_stage(uint32_t n) {
    (void)n;
}
static inline void standalone_tick(uint32_t began, bool audio) {
    (void)began;
    (void)audio;
}
static inline void standalone_end(void) {
}
#endif

#endif
