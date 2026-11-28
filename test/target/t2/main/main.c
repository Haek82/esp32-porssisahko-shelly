#include "brd.h"
void app_main(void)
{
    uint16_t x, y;
    brd_init();
    (void)brd_touch_get(&x, &y);
    (void)brd_touch_recoveries();
    (void)brd_selftest_run();
}
