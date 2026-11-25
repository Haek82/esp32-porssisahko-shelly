/* Compile check for main/app_setup.c. Not part of the firmware. */
#include "app_setup.h"
#include "esp_timer.h"
#include "net.h"
#include "set_nvs.h"

void app_main(void)
{
    char ssid[33], pass[12];
    set_nvs_init();
    net_init();
    net_ap_start(ssid, sizeof ssid, pass, sizeof pass);
    app_setup_start(true);
    /* STA variant: app_setup_start(false); app_setup_set_pin("123456", esp_timer_get_time() / 1000 + 600000); */
}
