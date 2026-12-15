#include "button.h"

bool button_sample(struct button *button, bool pressed, uint32_t now_ms) {
    if (pressed != button->raw) {
        button->raw = pressed;
        button->changed_ms = now_ms;
    }
    if (pressed == button->stable || now_ms - button->changed_ms < 20u) {
        return false;
    }
    button->stable = pressed;
    return pressed;
}
