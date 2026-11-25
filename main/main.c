/* Bring-up main (T2): board, optional self-test, LVGL and a test screen. T9 replaces this. */
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

#include "brd.h"
#include "ui_core.h"
#include "ui_theme.h"

static const char *TAG = "main";

static bool s_on = true;
static lv_obj_t *s_btn;

static void btn_cb(lv_event_t *e)
{
    (void)e;
    s_on = !s_on;
    lv_obj_set_style_bg_color(s_btn, s_on ? UI_COL_PLUG : UI_COL_OFF, 0);
    lv_obj_t *l = lv_obj_get_child(s_btn, 0);
    lv_label_set_text(l, s_on ? "PÄÄLLÄ" : "POIS");
}

/* Runs in the UI task with ui_lock held. */
static void build_test_screen(void)
{
    lv_obj_t *scr = lv_screen_active();

    lv_obj_t *l = ui_label(scr, UI_FONT_30, UI_COL_WHITE, "PÖRSSISÄHKÖ FI");
    lv_obj_align(l, LV_ALIGN_TOP_LEFT, 24, 16);

    l = ui_label(scr, UI_FONT_22, UI_COL_LGREY, "Ääkköset: äöå ÄÖÅ – ≤ ≥ · ° … ‹ › •");
    lv_obj_align(l, LV_ALIGN_TOP_LEFT, 24, 80);

    l = ui_label(scr, UI_FONT_14, UI_COL_GREY, "14 px: Hinnat  Pistorasiat  Asetukset  äöå ÄÖÅ");
    lv_obj_align(l, LV_ALIGN_TOP_LEFT, 24, 124);

    l = ui_label(scr, UI_FONT_NUM, UI_COL_AMBER, "9,02");
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 24, -20);

    l = ui_label(scr, UI_FONT_26, UI_COL_GREY, "c/kWh");
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 360, 10);

    s_btn = ui_button(scr, UI_FONT_26, UI_COL_PLUG, UI_COL_BG, "PÄÄLLÄ");
    lv_obj_set_size(s_btn, 260, 90);
    lv_obj_align(s_btn, LV_ALIGN_BOTTOM_RIGHT, -40, -40);
    lv_obj_add_event_cb(s_btn, btn_cb, LV_EVENT_CLICKED, NULL);

    l = ui_label(scr, UI_FONT_16, UI_COL_GREY, "Kosketustesti: napautus vaihtaa värin");
    lv_obj_align(l, LV_ALIGN_BOTTOM_LEFT, 24, -24);
}

void app_main(void)
{
    ESP_LOGI(TAG, "porssi_panel bring-up");
    esp_err_t e = brd_init();
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "brd_init: %s (continuing)", esp_err_to_name(e));
    }
#if CONFIG_PS_SELFTEST
    int failed = brd_selftest_run();
    ESP_LOGI(TAG, "self-test: %d failed step(s)", failed);
#endif
    ui_start(build_test_screen);
}
