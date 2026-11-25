/* T7 check: board + UI on demo data (no network, no app task). */
#include "esp_log.h"

#include "brd.h"
#include "ui_core.h"
#include "ui_frame.h"

void app_main(void)
{
    esp_err_t e = brd_init();
    if (e != ESP_OK) {
        ESP_LOGE("t7", "brd_init: %s (continuing)", esp_err_to_name(e));
    }
    ui_start(ui_app_build);
}
