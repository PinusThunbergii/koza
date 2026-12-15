#include "button.h"

static volatile uint32_t checkpoint __attribute__((section(".mailbox")));
static struct button button;

int main(void) {
    checkpoint = 0;
    if (!button_sample(&button, true, 0) && button_sample(&button, true, 20)) {
        checkpoint = 0x4B4F5A41u;
    }
    for (;;) {
        __asm volatile("wfi");
    }
}
