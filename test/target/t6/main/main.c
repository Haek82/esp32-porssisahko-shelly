/* Compile check for the settings NVS backend. Not part of the firmware. */
#include "set.h"
#include "set_nvs.h"

void app_main(void)
{
    static set_all_t s;
    if (set_nvs_init() != ESP_OK) {
        return;
    }
    const set_backend_t *b = set_nvs_backend();
    set_load(b, &s);
    set_save_ui_page(b, s.ui_page);
}
