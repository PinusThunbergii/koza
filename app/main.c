#include "button.h"
#include "io.h"
#include "timer.h"

enum { HISTORY = 8 };

struct event {
    uint32_t time_ms;
    uint32_t color;
};

// Only the foreground writes the mailbox. Read it while the CPU is paused.
static volatile struct {
    uint32_t checkpoint;
    uint32_t ticks;
    uint32_t presses;
    uint32_t missed;
    struct event trace[HISTORY];
} report __attribute__((section(".mailbox")));

static struct button button;

int main(void) {
    report.checkpoint = 0;
    report.ticks = 0;
    report.presses = 0;
    report.missed = 0;
    board_init();
    timer_start();
    uint32_t last = 0;
    uint32_t color = 1;
    for (;;) {
        uint32_t now = timer_ms();
        if (now == last) {
            __asm volatile("wfi");
            continue;
        }
        report.missed += now - last - 1u;
        last = now;
        if (button_sample(&button, board_pressed(), now)) {
            board_rgb(color);
            const uint32_t slot = report.presses % HISTORY;
            report.trace[slot].time_ms = now;
            report.trace[slot].color = color;
            ++report.presses;
            color = color == 4u ? 1u : color << 1;
        }
        report.ticks = now;
        report.checkpoint = 0x4B4F5A41u;
    }
}
