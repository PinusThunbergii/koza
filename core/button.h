#ifndef KOZA_BUTTON_H
#define KOZA_BUTTON_H

#include <stdbool.h>
#include <stdint.h>

struct button {
    uint32_t changed_ms;
    bool raw;
    bool stable;
};

// Returns true only on a debounced press. Sample at least once per millisecond.
bool button_sample(struct button *button, bool pressed, uint32_t now_ms);

#endif
