/* Start-up screen: "Yhdistetään Wi-Fiin…", "Haetaan aikaa…", "Haetaan hintoja…". */
#include <stdio.h>
#include <string.h>

#include "esp_timer.h"
#include "ui_frame.h"

#define Y(v) ((v) - 58)

static lv_obj_t *s_dot[3], *s_lbl[3], *l_info, *l_err;

void ui_splash_build(lv_obj_t *p)
{
    static const char *const names[3] = {"Yhdistetään Wi-Fiin…", "Haetaan aikaa…", "Haetaan hintoja…"};
    for (int i = 0; i < 3; i++) {
        int y = 250 + i * 64;
        s_dot[i] = ui_box(p, 330, Y(y) - 14, 18, 18, 9, true, UI_COL_DGREY, 0, UI_COL_DGREY);
        s_lbl[i] = ui_text(p, UI_FONT_30, UI_COL_DGREY, LV_TEXT_ALIGN_LEFT, 372, Y(y) + 8, 0, names[i]);
    }
    l_info = ui_text(p, UI_FONT_18, UI_COL_GREY, LV_TEXT_ALIGN_CENTER, 512, Y(470), 800, "");
    l_err = ui_text(p, UI_FONT_16, UI_COL_ERR, LV_TEXT_ALIGN_CENTER, 512, Y(500), 800, "");
}

void ui_splash_update(const app_snapshot_t *s, bool force)
{
    (void)force;
    int cur = s->net != NET_CONNECTED ? 0 : (!s->time_valid ? 1 : 2);
    bool beat = (esp_timer_get_time() / 1000000) & 1;
    for (int i = 0; i < 3; i++) {
        lv_color_t dot = i < cur ? UI_COL_GREEN : (i == cur ? (beat ? UI_COL_PLUG : UI_COL_WHITE) : UI_COL_DGREY);
        lv_color_t txt = i < cur ? UI_COL_GREY : (i == cur ? UI_COL_WHITE : UI_COL_DGREY);
        lv_obj_set_style_bg_color(s_dot[i], dot, 0);
        ui_set_color(s_lbl[i], txt);
    }
    char b[64] = "";
    if (cur == 0 && s->cfg.net.ssid[0]) {
        snprintf(b, sizeof b, "Verkko: %s", s->cfg.net.ssid);
    }
    ui_set_text(l_info, b);
    ui_set_text(l_err, cur == 2 ? s->price_err : "");
}
