/* Pörssisähkö panel (T9): boot flow.
 *   board (+ optional self-test) -> settings -> time zone -> app state -> UI -> net
 *   -> setup mode (SoftAP + setup page) when the network settings are incomplete or the RTC flag
 *      asks for it (panel button Asetukset -> "Asetustila"), else station mode. Setup mode is never
 *      entered by itself: without Wi-Fi the station keeps reconnecting and the app task only logs a
 *      reminder after 120 s offline (APP_OFFLINE_LOG_MS).
 *   -> app task (prices, plug polling, controller; app_task.c). */
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_app_desc.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_psram.h"
#include "esp_system.h"
#include "sdkconfig.h"

#include "app_priv.h"
#include "app_setup.h"
#include "brd.h"
#include "net.h"
#include "set.h"
#include "set_nvs.h"
#include "ui_core.h"
#include "ui_frame.h"

static const char *TAG = "main";

#define PS_TZ "EET-2EEST,M3.5.0/3,M10.5.0/4"

/* Settings incl. secrets: static (not on the 3.5 KB main stack), wiped once handed over. */
static set_all_t s_cfg;

void app_main(void)
{
    const esp_app_desc_t *d = esp_app_get_description();
    ESP_LOGI(TAG, "%s %s (IDF %s), reset reason %d", d->project_name, d->version, d->idf_ver,
             (int)esp_reset_reason());
    ESP_LOGI(TAG, "PSRAM %u B, free %u B; internal free %u B", (unsigned)esp_psram_get_size(),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));

    /* Take the RTC flag first: it must be cleared on every boot. */
    bool flag_setup = app_boot_take_setup_flag();

    esp_err_t e = brd_init();
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "brd_init: %s (continuing)", esp_err_to_name(e));
    }
#if CONFIG_PS_SELFTEST
    int failed = brd_selftest_run();
    ESP_LOGI(TAG, "self-test: %d failed step(s)", failed);
#endif

    /* Settings */
    set_defaults(&s_cfg);
    e = set_nvs_init();
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "settings storage: %s (defaults used)", esp_err_to_name(e));
    } else if (set_load(set_nvs_backend(), &s_cfg) != PS_OK) {
        ESP_LOGW(TAG, "settings: read error, defaults used where needed");
    }
    bool net_ok = set_net_complete(&s_cfg.net);
    bool setup_mode = flag_setup || !net_ok;
    ESP_LOGI(TAG, "settings: network %s, %d plug(s); mode %s%s", net_ok ? "complete" : "incomplete",
             (int)s_cfg.plug_count, setup_mode ? "SETUP" : "STA",
             flag_setup ? " (requested before restart)" : "");

    /* Local time for the UI and the logs; the app works in UTC. */
    setenv("TZ", PS_TZ, 1);
    tzset();

    /* App state before the UI: the UI reads snapshots from its first frame on. */
    e = app_init(&s_cfg, setup_mode);
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "app_init: %s", esp_err_to_name(e));
    }
    if (!ui_start(ui_app_build)) {
        ESP_LOGE(TAG, "UI could not start (control keeps running)");
    }

    e = net_init();
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "net_init: %s", esp_err_to_name(e));
    } else if (setup_mode) {
        char ssid[33] = "", pass[16] = "";
        e = net_ap_start(ssid, sizeof ssid, pass, sizeof pass);
        if (e != ESP_OK) {
            ESP_LOGE(TAG, "setup AP: %s", esp_err_to_name(e));
        } else {
            app_set_ap_info(ssid, pass);   /* shown on the screen only, never logged */
            e = app_setup_start(true);
            if (e != ESP_OK) {
                ESP_LOGE(TAG, "setup server: %s", esp_err_to_name(e));
            }
            ESP_LOGI(TAG, "setup mode: access point and setup page up");
        }
        memset(pass, 0, sizeof pass);
    } else {
        e = net_sta_start(s_cfg.net.ssid, s_cfg.net.pass);
        if (e != ESP_OK) {
            ESP_LOGE(TAG, "net_sta_start: %s", esp_err_to_name(e));
        }
    }

    e = app_start(&s_cfg.net);
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "app_start: %s", esp_err_to_name(e));
    }
    /* The app task keeps its own copy of the Shelly host/key; the Wi-Fi driver its own credentials. */
    memset(&s_cfg, 0, sizeof s_cfg);
    app_log_heap("boot");
}
