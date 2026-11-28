/* Asetukset: control settings of the selected plug (draft + 24 h preview), network card,
 * "Asetussivu" overlay (URL, PIN, QR) and the "Asetustila" confirmation. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "esp_attr.h"
#include "esp_timer.h"
#include "ui_frame.h"

#define PV_X 32
#define PV_Y 372
#define PV_W 570
#define PV_H 22
#define PV_SLOTS 96

typedef struct {
    ctl_mode_t mode;
    float      low, high;
    bool       valid;
} draft_t;

typedef struct {
    uint8_t on[PV_SLOTS];     /* 1 = planned ON */
    bool    manual;
} preview_t;

static draft_t s_draft;
static preview_t s_pv EXT_RAM_BSS_ATTR;
static uint32_t s_sig;
static uint32_t s_net_sig;

static lv_obj_t *l_title, *l_none, *g_ctl, *s_pvobj;
static lv_obj_t *l_low, *l_high, *l_pv_l, *l_pv_r, *l_sum;
static lv_obj_t *b_minus[2], *b_plus[2];
static ui_seg_t s_seg;
static ui_sel_t s_selw;
/* network card */
static lv_obj_t *n_val[5], *n_dot[2], *n_err;
static int s_rep;

/* overlay state (valid between open and the DELETE event) */
static lv_obj_t *ov_url, *ov_pin, *ov_valid;
static bool ov_had_pin;   /* a PIN has been shown: its disappearance means the page was closed (5 wrong PINs, expiry) */

/* ---- Draft ---------------------------------------------------------------------------------- */
static void draft_load(const app_snapshot_t *s)
{
    int i = ui_sel_plug();
    if (s->cfg.plug_count == 0) {
        s_draft.valid = false;
        return;
    }
    s_draft.valid = true;
    s_draft.mode = s->cfg.plug[i].mode;
    s_draft.low = s->cfg.plug[i].thr.on_below;
    s_draft.high = s->cfg.plug[i].thr.off_above;
}

void ui_settings_open(void)
{
    draft_load(ui_snap());
    s_sig = 0;
    s_net_sig = 0;
}

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

static void step_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    int ud = (int)(intptr_t)lv_event_get_user_data(e);
    int key = ud >> 1, plus = ud & 1;
    if (code == LV_EVENT_PRESSED) {
        s_rep = 0;
        return;
    }
    float st = 0.5f;
    if (code == LV_EVENT_LONG_PRESSED_REPEAT) {
        s_rep++;
        st = s_rep < 12 ? 0.5f : (s_rep < 30 ? 1.0f : 2.5f);
    } else if (code != LV_EVENT_CLICKED) {
        return;
    }
    if (!s_draft.valid) {
        return;
    }
    float d = plus ? st : -st;
    if (key == 0) {
        s_draft.low = clampf(s_draft.low + d, -5.0f, s_draft.high);
    } else {
        s_draft.high = clampf(s_draft.high + d, s_draft.low, 100.0f);
    }
    ui_settings_update(ui_snap(), true);
}

static void mode_cb(lv_event_t *e)
{
    s_draft.mode = ui_seg_event_idx(e) == 0 ? CTL_MODE_AUTO : CTL_MODE_MANUAL;
    ui_settings_update(ui_snap(), true);
}

static void sel_cb(lv_event_t *e)
{
    int n = ui_snap()->cfg.plug_count;
    if (n < 2) {
        return;
    }
    int i = ui_sel_plug() + ui_sel_event_dir(&s_selw, e);
    ui_set_sel_plug((i + n) % n);
    draft_load(ui_snap());
    ui_settings_update(ui_snap(), true);
}

static void cancel_cb(lv_event_t *e)
{
    (void)e;
    ui_show_page(UI_PAGE_PLUGS);
}

static void save_cb(lv_event_t *e)
{
    (void)e;
    if (s_draft.valid) {
        ctl_thr_t t = {.on_below = s_draft.low, .off_above = s_draft.high};
        app_plug_set_control(ui_sel_plug(), s_draft.mode, t);
        ui_toast("Tallennettu");
    }
    ui_show_page(UI_PAGE_PLUGS);
}

/* ---- Overlays ------------------------------------------------------------------------------------ */
static void ov_deleted(lv_event_t *e)
{
    (void)e;
    ov_url = ov_pin = ov_valid = NULL;
    ov_had_pin = false;
}

static void ov_close_cb(lv_event_t *e)
{
    (void)e;
    app_setup_page_close();
    ui_overlay_close();
}

static void ov_plain_close_cb(lv_event_t *e)
{
    (void)e;
    ui_overlay_close();
}

static void ov_enter_setup_cb(lv_event_t *e)
{
    (void)e;
    ui_overlay_close();
    app_enter_setup_mode();
}

static void ov_info_refresh(const app_snapshot_t *s)
{
    if (!ov_pin) {
        return;
    }
    char b[32];
    if (s->pin[0]) {
        ov_had_pin = true;
        size_t n = strlen(s->pin);
        if (n == 6) {
            snprintf(b, sizeof b, "%.3s %.3s", s->pin, s->pin + 3);
        } else {
            snprintf(b, sizeof b, "%s", s->pin);
        }
        ui_set_text(ov_pin, b);
        int64_t now = esp_timer_get_time() / 1000;
        int64_t left = s->pin_until - now;
        int min = left <= 0 ? 0 : (int)((left + 59999) / 60000);
        if (min > 10) {
            min = 10;
        }
        snprintf(b, sizeof b, "Voimassa %d min", min);
        ui_set_text(ov_valid, b);
    } else {
        ui_set_text(ov_pin, "- - -");
        ui_set_text(ov_valid, "PIN ei käytössä");
        if (ov_had_pin) {
            ui_overlay_close();
            ui_toast("Asetussivu suljettu");
        }
    }
}

static void info_open_cb(lv_event_t *e)
{
    (void)e;
    const app_snapshot_t *s = ui_snap();
    app_setup_page_open();
    lv_obj_t *ov = ui_overlay_open();
    const int x = 132, y = 70, w = 760, h = 440;
    lv_obj_t *pn = ui_box(ov, x, y, w, h, 16, true, lv_color_hex(0x0C0E10), 2, UI_COL_LGREY);
    lv_obj_add_event_cb(pn, ov_deleted, LV_EVENT_DELETE, NULL);
    lv_obj_add_flag(pn, LV_OBJ_FLAG_CLICKABLE);
    /* children use screen coordinates relative to the panel's top-left (+ border 2) */
    ui_text(pn, UI_FONT_30, UI_COL_WHITE, LV_TEXT_ALIGN_LEFT, 30, 52, 0, "Asetussivu");
    ui_text(pn, UI_FONT_18, UI_COL_LGREY, LV_TEXT_ALIGN_LEFT, 30, 94, 0, "Avaa puhelimella tai tietokoneella samassa verkossa:");
    char url[48];
    snprintf(url, sizeof url, "http://%s", s->ip[0] ? s->ip : "-");
    ov_url = ui_text(pn, UI_FONT_30, UI_COL_PLUG, LV_TEXT_ALIGN_LEFT, 30, 140, 0, url);
    ui_text(pn, UI_FONT_18, UI_COL_LGREY, LV_TEXT_ALIGN_LEFT, 30, 196, 0, "PIN-koodi");
    ov_pin = ui_text(pn, UI_FONT_30, UI_COL_WHITE, LV_TEXT_ALIGN_LEFT, 30, 250, 0, "");
    lv_obj_set_style_text_letter_space(ov_pin, 8, 0);
    ov_valid = ui_text(pn, UI_FONT_16, UI_COL_GREY, LV_TEXT_ALIGN_LEFT, 30, 284, 0, "");
    ov_info_refresh(s);

    lv_obj_t *qr = lv_qrcode_create(pn);
    lv_qrcode_set_size(qr, 240);
    lv_qrcode_set_dark_color(qr, lv_color_hex(0x000000));
    lv_qrcode_set_light_color(qr, lv_color_hex(0xFFFFFF));
    lv_qrcode_set_quiet_zone(qr, true);
    lv_obj_set_pos(qr, w - 272, 40);
    lv_obj_set_style_radius(qr, 10, 0);
    char data[56];
    snprintf(data, sizeof data, "http://%s/", s->ip);
    lv_qrcode_update(qr, data, strlen(data));
    ui_text(pn, UI_FONT_14, UI_COL_GREY, LV_TEXT_ALIGN_CENTER, w - 152, 310, 240, "Skannaa avataksesi");
    ui_btn(pn, 30, h - 92, 220, 60, UI_FONT_22, "Sulje", UI_BTN_OUTLINE, ov_close_cb, NULL);
}

static void setup_open_cb(lv_event_t *e)
{
    (void)e;
    lv_obj_t *ov = ui_overlay_open();
    lv_obj_t *pn = ui_box(ov, 212, 120, 600, 340, 16, true, lv_color_hex(0x0C0E10), 2, UI_COL_LGREY);
    lv_obj_add_flag(pn, LV_OBJ_FLAG_CLICKABLE);
    ui_text(pn, UI_FONT_30, UI_COL_WHITE, LV_TEXT_ALIGN_LEFT, 30, 56, 0, "Siirry asetustilaan?");
    ui_text(pn, UI_FONT_18, UI_COL_LGREY, LV_TEXT_ALIGN_LEFT, 30, 106, 0, "Paneeli käynnistyy uudelleen ja luo oman");
    ui_text(pn, UI_FONT_18, UI_COL_LGREY, LV_TEXT_ALIGN_LEFT, 30, 134, 0, "Wi-Fi-verkon, jonka kautta asetukset tehdään.");
    ui_text(pn, UI_FONT_18, UI_COL_LGREY, LV_TEXT_ALIGN_LEFT, 30, 176, 0, "Automaattiohjaus on pois käytöstä, kunnes");
    ui_text(pn, UI_FONT_18, UI_COL_LGREY, LV_TEXT_ALIGN_LEFT, 30, 204, 0, "asetukset on tallennettu tai tila peruttu.");
    ui_btn(pn, 30, 250, 200, 60, UI_FONT_22, "Peruuta", UI_BTN_DIM, ov_plain_close_cb, NULL);
    ui_btn(pn, 250, 250, 320, 60, UI_FONT_22, "Käynnistä uudelleen", UI_BTN_PRIMARY, ov_enter_setup_cb, NULL);
}

/* ---- Näyttö (night mode) dialog ------------------------------------------------------------- */
static set_disp_t s_dd;                        /* draft while the dialog is open */
static lv_obj_t *d_val[2], *d_lbl[2], *d_minus[2], *d_plus[2];
static ui_seg_t d_seg;

static void d_deleted(lv_event_t *e)
{
    (void)e;
    d_val[0] = d_val[1] = d_lbl[0] = d_lbl[1] = NULL;
    d_minus[0] = d_minus[1] = d_plus[0] = d_plus[1] = NULL;
}

static void d_fmt(char *b, size_t cap, uint16_t min)
{
    snprintf(b, cap, "%02u:%02u", (unsigned)(min / 60), (unsigned)(min % 60));
}

static void d_refresh(void)
{
    if (!d_val[0]) {
        return;
    }
    bool en = s_dd.night;
    ui_seg_set(&d_seg, en ? 0 : 1, true);
    uint16_t v[2] = {s_dd.off_min, s_dd.on_min};
    for (int k = 0; k < 2; k++) {
        char b[8];
        d_fmt(b, sizeof b, v[k]);
        ui_set_text(d_val[k], b);
        ui_set_color(d_val[k], en ? UI_COL_WHITE : UI_COL_GREY);
        ui_set_color(d_lbl[k], en ? UI_COL_LGREY : UI_COL_GREY);
        ui_btn_set(d_minus[k], UI_BTN_DIM, en);
        ui_btn_set(d_plus[k], UI_BTN_DIM, en);
    }
}

static void d_mode_cb(lv_event_t *e)
{
    s_dd.night = ui_seg_event_idx(e) == 0;
    d_refresh();
}

static void d_step_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    int ud = (int)(intptr_t)lv_event_get_user_data(e);
    int key = ud >> 1, plus = ud & 1;
    if ((code != LV_EVENT_CLICKED && code != LV_EVENT_LONG_PRESSED_REPEAT) || !s_dd.night) {
        return;
    }
    uint16_t *m = key == 0 ? &s_dd.off_min : &s_dd.on_min;
    *m = (uint16_t)((*m + (plus ? 15 : 1440 - 15)) % 1440);
    d_refresh();
}

static void d_save_cb(lv_event_t *e)
{
    (void)e;
    app_set_display(&s_dd);
    ui_overlay_close();
    ui_toast("Tallennettu");
}

static void d_step_build(lv_obj_t *p, int y, const char *label, int key)
{
    const int bx = 250;
    d_lbl[key] = ui_text(p, UI_FONT_22, UI_COL_LGREY, LV_TEXT_ALIGN_LEFT, 30, y + 42, 0, label);
    void *dm = (void *)(intptr_t)(key << 1), *dp = (void *)(intptr_t)((key << 1) | 1);
    d_minus[key] = ui_btn(p, bx, y, 68, 62, UI_FONT_30, "–", UI_BTN_DIM, d_step_cb, dm);
    d_plus[key] = ui_btn(p, bx + 252, y, 68, 62, UI_FONT_30, "+", UI_BTN_DIM, d_step_cb, dp);
    lv_obj_add_event_cb(d_minus[key], d_step_cb, LV_EVENT_LONG_PRESSED_REPEAT, dm);
    lv_obj_add_event_cb(d_plus[key], d_step_cb, LV_EVENT_LONG_PRESSED_REPEAT, dp);
    ui_box(p, bx + 80, y, 160, 62, 10, true, UI_COL_BG, 2, UI_COL_CARD_LINE);
    d_val[key] = ui_text(p, UI_FONT_30, UI_COL_WHITE, LV_TEXT_ALIGN_CENTER, bx + 160, y + 43, 160, "");
}

static void disp_open_cb(lv_event_t *e)
{
    (void)e;
    s_dd = ui_snap()->cfg.disp;
    if (!set_disp_valid(&s_dd)) {
        set_disp_t d = {false, 22 * 60, 7 * 60};
        s_dd = d;
    }
    lv_obj_t *ov = ui_overlay_open();
    const int w = 640, h = 500;
    lv_obj_t *pn = ui_box(ov, 192, 50, w, h, 16, true, lv_color_hex(0x0C0E10), 2, UI_COL_LGREY);
    lv_obj_add_event_cb(pn, d_deleted, LV_EVENT_DELETE, NULL);
    lv_obj_add_flag(pn, LV_OBJ_FLAG_CLICKABLE);
    ui_text(pn, UI_FONT_30, UI_COL_WHITE, LV_TEXT_ALIGN_LEFT, 30, 52, 0, "Näyttö");
    ui_text(pn, UI_FONT_22, UI_COL_LGREY, LV_TEXT_ALIGN_LEFT, 30, 127, 0, "Yötila");
    ui_seg_create(&d_seg, pn, 250, 90, 320, 56, d_mode_cb, NULL);
    lv_label_set_text(lv_obj_get_child(d_seg.half[0], 0), "PÄÄLLÄ");
    lv_label_set_text(lv_obj_get_child(d_seg.half[1], 0), "POIS");
    d_step_build(pn, 166, "Näyttö sammuu", 0);
    d_step_build(pn, 244, "Näyttö syttyy", 1);
    ui_text(pn, UI_FONT_16, UI_COL_LGREY, LV_TEXT_ALIGN_LEFT, 30, 348, 0, "Kosketus herättää näytön minuutiksi.");
    ui_text(pn, UI_FONT_16, UI_COL_LGREY, LV_TEXT_ALIGN_LEFT, 30, 372, 0, "Pistorasioiden ohjaus jatkuu normaalisti myös yöllä.");
    ui_btn(pn, 30, h - 92, 200, 60, UI_FONT_22, "Peruuta", UI_BTN_DIM, ov_plain_close_cb, NULL);
    ui_btn(pn, 250, h - 92, 240, 60, UI_FONT_22, "Tallenna", UI_BTN_PRIMARY, d_save_cb, NULL);
    d_refresh();
}

/* ---- Preview strip --------------------------------------------------------------------------------- */
static void pv_draw(lv_event_t *e)
{
    lv_layer_t *l = lv_event_get_layer(e);
    const int sw_n = PV_SLOTS;
    int run0 = 0, runc = -1;
    for (int j = 0; j <= sw_n; j++) {
        int cc = j < sw_n ? s_pv.on[j] : -1;
        if (cc != runc) {
            if (runc >= 0) {
                ui_d_rect(l, runc ? UI_COL_PLUG : lv_color_hex(0x2A2A2A), LV_OPA_COVER, PV_X + run0 * PV_W / sw_n, PV_Y,
                          PV_X + j * PV_W / sw_n - 1, PV_Y + PV_H - 1, 0);
            }
            run0 = j;
            runc = cc;
        }
    }
}

static void preview_data(const app_snapshot_t *s, char *sum, size_t sumcap, char *right, size_t rcap)
{
    memset(&s_pv, 0, sizeof s_pv);
    s_pv.manual = s_draft.mode != CTL_MODE_AUTO;
    right[0] = 0;
    if (s_pv.manual) {
        snprintf(sum, sumcap, "Käsiohjaus: ei automaattisia kytkentöjä");
        snprintf(right, rcap, "+24 h");
        return;
    }
    if (!s->time_valid) {
        snprintf(sum, sumcap, "Aika ei tiedossa");
        return;
    }
    ctl_thr_t t = {.on_below = s_draft.low, .off_above = s_draft.high};
    int8_t *pl = ui_plan_buf();
    ctl_plan(CTL_MODE_AUTO, &t, NULL, ui_plug_state(s, ui_sel_plug()) == UI_PS_ON, &s->prices, s->now, pl);
    ps_utc_t base = (s->now / PS_SLOT_SEC) * PS_SLOT_SEC;
    for (int j = 0; j < PV_SLOTS; j++) {
        int idx = pr_index_at(&s->prices, base + (ps_utc_t)PS_SLOT_SEC * j);
        s_pv.on[j] = (idx >= 0 && pl[idx] == 1) ? 1 : 0;
    }
    ctl_summary_t sm = ctl_summarize(&s->prices, pl, s->now, 86400);
    char h[16], p[16];
    ui_fmt_1(h, sizeof h, sm.on_hours);
    if (!isnan(sm.avg_on_price) && sm.on_hours > 0) {
        ui_fmt_price(p, sizeof p, sm.avg_on_price);
        snprintf(sum, sumcap, "%s h päällä seuraavan 24 h aikana, keskihinta %s c", h, p);
    } else {
        snprintf(sum, sumcap, "%s h päällä seuraavan 24 h aikana", h);
    }
    snprintf(right, rcap, sm.truncated ? "hinnat loppuvat" : "+24 h");
}

/* ---- Build ---------------------------------------------------------------------------------------------- */
static void stepper_build(lv_obj_t *p, int y, const char *label, int key, lv_obj_t **val)
{
    const int x = 32, bx = x + 250;
    ui_text(p, UI_FONT_22, UI_COL_LGREY, LV_TEXT_ALIGN_LEFT, x, y + 42, 0, label);
    void *dm = (void *)(intptr_t)(key << 1), *dp = (void *)(intptr_t)((key << 1) | 1);
    b_minus[key] = ui_btn(p, bx, y, 68, 62, UI_FONT_30, "–", UI_BTN_DIM, step_cb, dm);
    b_plus[key] = ui_btn(p, bx + 252, y, 68, 62, UI_FONT_30, "+", UI_BTN_DIM, step_cb, dp);
    lv_obj_add_event_cb(b_minus[key], step_cb, LV_EVENT_PRESSED, dm);
    lv_obj_add_event_cb(b_minus[key], step_cb, LV_EVENT_LONG_PRESSED_REPEAT, dm);
    lv_obj_add_event_cb(b_plus[key], step_cb, LV_EVENT_PRESSED, dp);
    lv_obj_add_event_cb(b_plus[key], step_cb, LV_EVENT_LONG_PRESSED_REPEAT, dp);
    ui_box(p, bx + 80, y, 160, 62, 10, true, UI_COL_BG, 2, UI_COL_CARD_LINE);
    *val = ui_text(p, UI_FONT_30, key == 0 ? UI_COL_PLUG : UI_COL_WHITE, LV_TEXT_ALIGN_CENTER, bx + 160, y + 43, 160, "");
}

void ui_settings_build(lv_obj_t *parent)
{
    const int x = 32, top = 58;
    l_title = ui_text(parent, UI_FONT_26, UI_COL_WHITE, LV_TEXT_ALIGN_LEFT, x, top + 46, 380, "");
    ui_sel_create(&s_selw, parent, 430, 62, sel_cb, NULL);
    l_none = ui_text(parent, UI_FONT_22, UI_COL_LGREY, LV_TEXT_ALIGN_LEFT, x, 200, 580, "Ei pistorasioita. Lisää ne asetussivulla.");

    g_ctl = ui_obj(parent);
    lv_obj_remove_flag(g_ctl, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(g_ctl, 0, 0);
    lv_obj_set_size(g_ctl, 640, 540);
    int y = top + 74;
    ui_text(g_ctl, UI_FONT_22, UI_COL_LGREY, LV_TEXT_ALIGN_LEFT, x, y + 37, 0, "Ohjaustila");
    ui_seg_create(&s_seg, g_ctl, x + 250, y, 320, 56, mode_cb, NULL);
    y += 78;
    stepper_build(g_ctl, y, "Päälle kun hinta ≤", 0, &l_low);
    y += 80;
    stepper_build(g_ctl, y, "Pois kun hinta ≥", 1, &l_high);
    y += 82;   /* = PV_Y */

    s_pvobj = ui_obj(g_ctl);
    lv_obj_remove_flag(s_pvobj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(s_pvobj, PV_X, PV_Y);
    lv_obj_set_size(s_pvobj, PV_W, PV_H);
    lv_obj_add_event_cb(s_pvobj, pv_draw, LV_EVENT_DRAW_MAIN, NULL);
    l_pv_l = ui_text(g_ctl, UI_FONT_14, UI_COL_GREY, LV_TEXT_ALIGN_LEFT, x, y + 42, 100, "");
    l_pv_r = ui_text(g_ctl, UI_FONT_14, UI_COL_GREY, LV_TEXT_ALIGN_RIGHT, x + PV_W, y + 42, 200, "");
    l_sum = ui_text(g_ctl, UI_FONT_16, UI_COL_LGREY, LV_TEXT_ALIGN_LEFT, x, y + 68, 600, "");

    ui_btn(g_ctl, x, 462, 200, 62, UI_FONT_22, "Peruuta", UI_BTN_DIM, cancel_cb, NULL);
    ui_btn(g_ctl, x + 220, 462, 240, 62, UI_FONT_22, "Tallenna", UI_BTN_PRIMARY, save_cb, NULL);

    /* network card */
    const int nx = 660, nw = 348, ny = top + 16;
    ui_box(parent, nx, ny, nw, 450, 14, true, UI_COL_CARD, 2, UI_COL_CARD_LINE);
    ui_text(parent, UI_FONT_22, UI_COL_WHITE, LV_TEXT_ALIGN_LEFT, nx + 18, ny + 36, 0, "Verkko ja Shelly");
    static const char *const keys[5] = {"Wi-Fi", "IP-osoite", "Shelly Cloud", "Pistorasiat", "Yötila"};
    int ry = ny + 76;
    for (int k = 0; k < 5; k++) {
        ui_text(parent, UI_FONT_16, UI_COL_GREY, LV_TEXT_ALIGN_LEFT, nx + 18, ry, 0, keys[k]);
        n_val[k] = ui_text(parent, UI_FONT_18, UI_COL_WHITE, LV_TEXT_ALIGN_RIGHT, nx + nw - 18, ry, 220, "");
        if (k == 0 || k == 2) {
            n_dot[k / 2] = ui_box(parent, 0, ry - 11, 10, 10, 5, true, UI_COL_GREEN, 0, UI_COL_GREEN);
        }
        ry += 36;
    }
    /* Shelly error reason: one line in the gap above the buttons, ends with ... when too long */
    n_err = ui_text(parent, UI_FONT_14, UI_COL_ERR, LV_TEXT_ALIGN_LEFT, nx + 18, ny + 244, nw - 36, "");
    lv_label_set_long_mode(n_err, LV_LABEL_LONG_DOT);
    ui_btn(parent, nx + 18, ny + 256, nw - 36, 56, UI_FONT_22, "Näyttö", UI_BTN_OUTLINE, disp_open_cb, NULL);
    ui_btn(parent, nx + 18, ny + 320, nw - 36, 56, UI_FONT_22, "Asetussivu", UI_BTN_OUTLINE, info_open_cb, NULL);
    ui_btn(parent, nx + 18, ny + 384, nw - 36, 48, UI_FONT_18, "Asetustila (oma Wi-Fi)", UI_BTN_QUIET, setup_open_cb, NULL);
}

/* ---- Update -------------------------------------------------------------------------------------------------- */
static void set_dot(lv_obj_t *dot, lv_obj_t *val, lv_color_t col, int right)
{
    int w = ui_text_width(UI_FONT_18, lv_label_get_text(val));
    lv_obj_set_x(dot, right - w - 12 - 10);
    lv_obj_set_style_bg_color(dot, col, 0);
}

static void net_update(const app_snapshot_t *s)
{
    char b[64];
    const int right = 660 + 348 - 18;
    bool conn = s->net == NET_CONNECTED;
    if (conn) {
        snprintf(b, sizeof b, "%s  %d dBm", s->cfg.net.ssid, (int)s->rssi);
    } else {
        snprintf(b, sizeof b, "%s", s->net == NET_CONNECTING ? "yhdistetään…" : "ei yhteyttä");
    }
    ui_set_text(n_val[0], b);
    set_dot(n_dot[0], n_val[0], conn ? UI_COL_GREEN : (s->net == NET_CONNECTING ? UI_COL_AMBER : UI_COL_ERR), right);
    ui_set_text(n_val[1], s->ip[0] ? s->ip : "–");
    bool sh = s->shelly_ok;
    ui_set_text(n_val[2], s->cfg.plug_count == 0 ? "–" : (sh ? "yhdistetty" : "ei yhteyttä"));
    set_dot(n_dot[1], n_val[2], sh ? UI_COL_GREEN : UI_COL_ERR, right);
    if (s->cfg.plug_count == 0) {
        lv_obj_add_flag(n_dot[1], LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_remove_flag(n_dot[1], LV_OBJ_FLAG_HIDDEN);
    }
    ui_set_text(n_err, (s->cfg.plug_count > 0 && !sh && s->shelly_err[0]) ? s->shelly_err : "");
    snprintf(b, sizeof b, "%d / %d", s->cfg.plug_count, PS_MAX_PLUGS);
    ui_set_text(n_val[3], b);
    if (s->cfg.disp.night) {
        snprintf(b, sizeof b, "%02u:%02u–%02u:%02u", (unsigned)(s->cfg.disp.off_min / 60),
                 (unsigned)(s->cfg.disp.off_min % 60), (unsigned)(s->cfg.disp.on_min / 60),
                 (unsigned)(s->cfg.disp.on_min % 60));
        ui_set_text(n_val[4], b);
    } else {
        ui_set_text(n_val[4], "pois");
    }
}

void ui_settings_update(const app_snapshot_t *s, bool force)
{
    ov_info_refresh(s);

    uint32_t nsig = ui_hash(0, &s->net, sizeof s->net);
    nsig = ui_hash(nsig, s->ip, sizeof s->ip);
    nsig = ui_hash(nsig, &s->rssi, sizeof s->rssi);
    nsig = ui_hash(nsig, &s->shelly_ok, sizeof s->shelly_ok);
    nsig = ui_hash(nsig, s->shelly_err, sizeof s->shelly_err);
    nsig = ui_hash(nsig, &s->cfg.plug_count, sizeof s->cfg.plug_count);
    nsig = ui_hash(nsig, s->cfg.net.ssid, sizeof s->cfg.net.ssid);
    nsig = ui_hash(nsig, &s->cfg.disp, sizeof s->cfg.disp);
    if (force || nsig != s_net_sig) {
        s_net_sig = nsig;
        net_update(s);
    }

    ui_sel_update(&s_selw, s);
    int n = s->cfg.plug_count;
    if (n == 0) {
        lv_obj_add_flag(g_ctl, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(l_none, LV_OBJ_FLAG_HIDDEN);
        ui_set_text(l_title, "Ohjaus");
        return;
    }
    lv_obj_remove_flag(g_ctl, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(l_none, LV_OBJ_FLAG_HIDDEN);
    if (!s_draft.valid) {
        draft_load(s);
    }

    int p = ui_sel_plug();
    char t[64];
    snprintf(t, sizeof t, "Ohjaus – %s", s->cfg.plug[p].name);
    ui_set_text(l_title, t);

    uint32_t sig = ui_hash(0, &s_draft, sizeof s_draft);
    int64_t slot = s->now / PS_SLOT_SEC;
    sig = ui_hash(sig, &slot, sizeof slot);
    sig = ui_hash(sig, &s->prices_at, sizeof s->prices_at);
    sig = ui_hash(sig, &s->prices.n, sizeof s->prices.n);
    ui_plug_state_t ps = ui_plug_state(s, p);
    sig = ui_hash(sig, &ps, sizeof ps);
    if (!force && sig == s_sig) {
        return;
    }
    s_sig = sig;

    char f[16], b[40];
    ui_fmt_1(f, sizeof f, s_draft.low);
    snprintf(b, sizeof b, "%s c", f);
    ui_set_text(l_low, b);
    ui_fmt_1(f, sizeof f, s_draft.high);
    snprintf(b, sizeof b, "%s c", f);
    ui_set_text(l_high, b);
    ui_seg_set(&s_seg, s_draft.mode == CTL_MODE_AUTO ? 0 : 1, true);

    char sum[96], right[24];
    preview_data(s, sum, sizeof sum, right, sizeof right);
    ui_set_text(l_sum, sum);
    ui_set_text(l_pv_r, right);
    if (s->time_valid) {
        ui_fmt_hhmm(b, sizeof b, (s->now / PS_SLOT_SEC) * PS_SLOT_SEC);
    } else {
        b[0] = 0;
    }
    ui_set_text(l_pv_l, b);
    lv_obj_invalidate(s_pvobj);
}
