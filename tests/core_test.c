#include "button.h"
#include "check.h"
#include "pads.h"

int main(void) {
    struct button button = {0};
    CHECK(!button_sample(&button, true, UINT32_MAX - 12u));
    CHECK(!button_sample(&button, false, UINT32_MAX - 11u));
    CHECK(!button_sample(&button, true, UINT32_MAX - 10u));
    CHECK(!button_sample(&button, true, 8));
    CHECK(button_sample(&button, true, 9));
    CHECK(!button_sample(&button, true, 10));
    CHECK(!button_sample(&button, false, 11));
    CHECK(!button_sample(&button, false, 31));
    CHECK(!button.stable);
    CHECK(!button_sample(&button, true, 32));
    CHECK(button_sample(&button, true, 52));
    for (uint32_t ms = 53; ms < 3053; ++ms) {
        CHECK(!button_sample(&button, true, ms));
    }
    CHECK(!button_sample(&button, false, 3053));
    CHECK(!button_sample(&button, false, 3073));
    CHECK(!button_sample(&button, true, 3074));
    CHECK(button_sample(&button, true, 3094));
    uint32_t gpio[2] = {0, 1};
    uint32_t pads[13] = {[1] = 0xffffffu, [2] = 0x3fu, [11] = 0xc0u};
    const struct t1_ports ports = {gpio, pads};
    CHECK(!t1_begin(ports));
    CHECK(gpio[1] == 1 && pads[1] == 0xffffffu && pads[2] == 0x3fu && pads[11] == 0xc0u &&
          pads[12] == 0);
    gpio[1] = 0;
    CHECK(t1_begin(ports));
    CHECK(gpio[1] == 14 && pads[1] == 0xf0000fu && pads[2] == 0x31 && pads[11] == 0xd0 &&
          pads[12] == 14);
    gpio[0] = 8;
    CHECK(t1_restore(ports));
    CHECK(gpio[0] == 0 && gpio[1] == 0 && pads[1] == 0xffffffu && pads[2] == 0x3fu &&
          pads[11] == 0xc0u && pads[12] == 0);
    return 0;
}
