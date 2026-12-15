#include "button.h"
#include <assert.h>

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
    return 0;
}
