#include "button.h"
#include <assert.h>
#include "pads.h"

int main(void) {
    struct button button = {0};
    assert(!button_sample(&button, true, UINT32_MAX - 12u));
    assert(!button_sample(&button, false, UINT32_MAX - 11u));
    assert(!button_sample(&button, true, UINT32_MAX - 10u));
    assert(!button_sample(&button, true, 8));
    assert(button_sample(&button, true, 9));
    assert(!button_sample(&button, true, 10));
    assert(!button_sample(&button, false, 11));
    assert(!button_sample(&button, false, 31));
    assert(!button.stable);
    assert(!button_sample(&button, true, 32));
    assert(button_sample(&button, true, 52));
    for (uint32_t ms = 53; ms < 3053; ++ms) {
        assert(!button_sample(&button, true, ms));
    }
    assert(!button_sample(&button, false, 3053));
    assert(!button_sample(&button, false, 3073));
    assert(!button_sample(&button, true, 3074));
    assert(button_sample(&button, true, 3094));
    uint32_t gpio[2] = {0, 1};
    uint32_t pads[13] = {[1] = 0xffffffu, [2] = 0x3fu, [11] = 0xc0u};
    const struct t1_ports ports = {gpio, pads};
    assert(!t1_begin(ports));
    assert(gpio[1] == 1 && pads[1] == 0xffffffu && pads[2] == 0x3fu && pads[11] == 0xc0u &&
           pads[12] == 0);
    gpio[1] = 0;
    assert(t1_begin(ports));
    assert(gpio[1] == 14 && pads[1] == 0xf0000fu && pads[2] == 0x31 && pads[11] == 0xd0 &&
           pads[12] == 14);
    gpio[0] = 8;
    assert(t1_restore(ports));
    assert(gpio[0] == 0 && gpio[1] == 0 && pads[1] == 0xffffffu && pads[2] == 0x3fu &&
           pads[11] == 0xc0u && pads[12] == 0);
    return 0;
}
