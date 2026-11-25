/* Setup-mode screen (own access point): steps 1-3, AP name/password, URL and the Wi-Fi QR code. */
#include <stdio.h>
#include <string.h>

#include "ui_frame.h"

/* This page lives in a container at screen y = 58: mockup y values are minus 58. */
#define Y(v) ((v) - 58)

static lv_obj_t *l_ssid, *l_pass, *s_qr, *l_wait;
static lv_obj_t *s_cancel;
static char s_qr_data[128];

static void cancel_cb(lv_event_t *e)
{
    (void)e;
    app_restart();
}

static void step(lv_obj_t *p, int n, int y, const char *title, lv_obj_t **big, const char *bigtext, lv_obj_t **small,
                 const char *smalltext)
{
    char nb[4];
    snprintf(nb, sizeof nb, "%d", n);
    ui_box(p, 58 - 18, Y(y - 8) - 18, 36, 36, 18, true, UI_COL_PLUG, 0, UI_COL_PLUG);
    ui_text(p, UI_FONT_18, UI_COL_BG, LV_TEXT_ALIGN_CENTER, 58, Y(y) - 1, 36, nb);
    ui_text(p, UI_FONT_22, UI_COL_LGREY, LV_TEXT_ALIGN_LEFT, 92, Y(y), 0, title);
    lv_obj_t *b = NULL, *s = NULL;
    if (bigtext) {
        b = ui_text(p, UI_FONT_30, UI_COL_PLUG, LV_TEXT_ALIGN_LEFT, 92, Y(y + 40), 560, bigtext);
    }
    if (smalltext) {
        s = ui_text(p, UI_FONT_18, UI_COL_WHITE, LV_TEXT_ALIGN_LEFT, 92, Y(y + (bigtext ? 70 : 32)), 560, smalltext);
    }
    if (big) {
        *big = b;
    }
    if (small) {
        *small = s;
    }
}

void ui_setup_build(lv_obj_t *p)
{
    ui_text(p, UI_FONT_30, UI_COL_WHITE, LV_TEXT_ALIGN_LEFT, 40, Y(116), 0, "Ensimmäinen käynnistys");
    ui_text(p, UI_FONT_18, UI_COL_LGREY, LV_TEXT_ALIGN_LEFT, 40, Y(150), 0, "Paneelilla ei ole vielä Wi-Fi- ja Shelly-asetuksia.");
    step(p, 1, 214, "Yhdistä puhelin Wi-Fi-verkkoon", &l_ssid, "", &l_pass, "");
    step(p, 2, 342, "Avaa selaimessa", NULL, "http://192.168.4.1", NULL, "Sivu aukeaa yleensä itsestään.");
    step(p, 3, 470, "Valitse kotiverkko ja anna Shelly-tiedot", NULL, NULL, NULL, "Paneeli käynnistyy uudelleen tallennuksen jälkeen.");

    lv_obj_t *wh = ui_box(p, 680, Y(96), 300, 300, 12, true, UI_COL_WHITE, 0, UI_COL_WHITE);
    (void)wh;
    s_qr = lv_qrcode_create(p);
    lv_qrcode_set_size(s_qr, 300);
    lv_qrcode_set_dark_color(s_qr, lv_color_hex(0x000000));
    lv_qrcode_set_light_color(s_qr, lv_color_hex(0xFFFFFF));
    lv_qrcode_set_quiet_zone(s_qr, true);
    lv_obj_set_pos(s_qr, 680, Y(96));
    lv_obj_set_style_radius(s_qr, 12, 0);
    lv_obj_add_flag(s_qr, LV_OBJ_FLAG_HIDDEN);
    ui_text(p, UI_FONT_16, UI_COL_LGREY, LV_TEXT_ALIGN_CENTER, 830, Y(430), 320, "Skannaa liittyäksesi verkkoon");
    s_cancel = ui_btn(p, 730, Y(456), 200, 56, UI_FONT_22, "Peruuta", UI_BTN_DIM, cancel_cb, NULL);
    lv_obj_add_flag(s_cancel, LV_OBJ_FLAG_HIDDEN);
    l_wait = ui_text(p, UI_FONT_16, UI_COL_GREY, LV_TEXT_ALIGN_CENTER, 830, Y(560), 320, "Odottaa yhteyttä…");
}

/* WIFI:T:WPA;S:<ssid>;P:<pass>;; with \ ; , : " escaped */
static void wifi_qr(char *out, size_t cap, const char *ssid, const char *pass)
{
    size_t n = 0;
    const char *parts[4] = {"WIFI:T:WPA;S:", ssid, ";P:", pass};
    for (int k = 0; k < 4; k++) {
        for (const char *c = parts[k]; *c && n + 3 < cap; c++) {
            if ((k == 1 || k == 3) && strchr("\\;,:\"", *c)) {
                out[n++] = '\\';
            }
            out[n++] = *c;
        }
    }
    if (n + 3 < cap) {
        out[n++] = ';';
        out[n++] = ';';
    }
    out[n] = 0;
}

void ui_setup_update(const app_snapshot_t *s, bool force)
{
    (void)force;
    char b[64];
    ui_set_text(l_ssid, s->ap_ssid[0] ? s->ap_ssid : "…");
    snprintf(b, sizeof b, "salasana  %s", s->ap_pass);
    ui_set_text(l_pass, s->ap_pass[0] ? b : "");
    if (s->ap_ssid[0] && s->ap_pass[0]) {
        char d[128];
        wifi_qr(d, sizeof d, s->ap_ssid, s->ap_pass);
        if (strcmp(d, s_qr_data) != 0) {
            snprintf(s_qr_data, sizeof s_qr_data, "%s", d);
            lv_qrcode_update(s_qr, s_qr_data, strlen(s_qr_data));
        }
        lv_obj_remove_flag(s_qr, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_qr, LV_OBJ_FLAG_HIDDEN);
    }
    /* "Peruuta" only when there is a stored network to go back to */
    bool have_net = s->cfg.net.ssid[0] && s->cfg.net.sh_host[0] && s->key_mask[0];
    if (have_net) {
        lv_obj_remove_flag(s_cancel, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_cancel, LV_OBJ_FLAG_HIDDEN);
    }
}
