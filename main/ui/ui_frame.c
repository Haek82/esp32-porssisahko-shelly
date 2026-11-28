/* UI frame (T7): header, tab bar, page switching, toast, overlay, snapshot polling, shared helpers. */
#include "ui_frame.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "esp_attr.h"
#include "esp_timer.h"

/* ---- State ----------------------------------------------------------------------- */
static app_snapshot_t s_snap EXT_RAM_BSS_ATTR;
static int8_t s_plan[PR_MAX_SLOTS] EXT_RAM_BSS_ATTR;

static int  s_sel;
static int  s_page = -1;
static bool s_booted;           /* prices for "now" seen once: the splash is not shown again */
static int64_t s_start_ms;
static bool s_restoring;

typedef enum { VIEW_SPLASH, VIEW_MAIN, VIEW_SETUP } view_t;
static view_t s_view = (view_t)-1;

static lv_obj_t *s_main, *s_setup, *s_splash;
static lv_obj_t *s_pages[3];
static lv_obj_t *s_tab[3], *s_tab_lbl[3], *s_tab_ind[3];

/* header */
static lv_obj_t *h_time, *h_dot, *h_chip, *h_mode;
static lv_obj_t *s_toast, *s_toast_lbl;
static lv_timer_t *s_toast_tmr;
static lv_obj_t *s_overlay;

#define SPLASH_GIVE_UP_MS 90000

const app_snapshot_t *ui_snap(void) { return &s_snap; }
int8_t *ui_plan_buf(void) { return s_plan; }
int ui_cur_page(void) { return s_page; }

int ui_sel_plug(void)
{
    int n = s_snap.cfg.plug_count;
    if (n <= 0) {
        return 0;
    }
    return s_sel >= n ? n - 1 : (s_sel < 0 ? 0 : s_sel);
}

void ui_set_sel_plug(int i) { s_sel = i < 0 ? 0 : i; }

ui_plug_state_t ui_plug_state(const app_snapshot_t *s, int i)
{
    if (i < 0 || i >= s->cfg.plug_count || i >= PS_MAX_PLUGS) {
        return UI_PS_NONE;
    }
    const app_plug_rt_t *p = &s->plug[i];
    if (p->st_at == 0 && p->err[0] == 0) {
        return UI_PS_UNKNOWN;
    }
    if (!p->st.found || !p->st.online) {
        return UI_PS_OFFLINE;
    }
    return p->st.on ? UI_PS_ON : UI_PS_OFF;
}

/* ---- Time / number format ------------------------------------------------------------ */
void ui_local_tm(ps_utc_t t, struct tm *out)
{
    time_t tt = (time_t)t;
    localtime_r(&tt, out);
}

ps_utc_t ui_local_midnight(ps_utc_t now, int day_offset)
{
    struct tm tm;
    ui_local_tm(now, &tm);
    tm.tm_hour = 0;
    tm.tm_min = 0;
    tm.tm_sec = 0;
    tm.tm_mday += day_offset;
    tm.tm_isdst = -1;
    return (ps_utc_t)mktime(&tm);
}

void ui_fmt_hhmm(char *buf, size_t cap, ps_utc_t t)
{
    struct tm tm;
    ui_local_tm(t, &tm);
    snprintf(buf, cap, "%02d:%02d", tm.tm_hour, tm.tm_min);
}

static void comma(char *s)
{
    for (; *s; s++) {
        if (*s == '.') {
            *s = ',';
        }
    }
}

void ui_fmt_price(char *buf, size_t cap, float v)
{
    snprintf(buf, cap, "%.2f", (double)v);
    comma(buf);
}

void ui_fmt_1(char *buf, size_t cap, float v)
{
    snprintf(buf, cap, "%.1f", (double)v);
    comma(buf);
}

void ui_fmt_int(char *buf, size_t cap, int v)
{
    if (v >= 1000) {
        snprintf(buf, cap, "%d\xC2\xA0%03d", v / 1000, v % 1000);
    } else {
        snprintf(buf, cap, "%d", v);
    }
}

void ui_fmt_when(char *buf, size_t cap, ps_utc_t t, ps_utc_t now)
{
    struct tm a, b;
    ui_local_tm(t, &a);
    ui_local_tm(now, &b);
    bool later = a.tm_year != b.tm_year ? a.tm_year > b.tm_year : a.tm_yday > b.tm_yday;
    snprintf(buf, cap, "%s %02d:%02d", later ? "huom" : "klo", a.tm_hour, a.tm_min);
}

uint32_t ui_hash(uint32_t h, const void *data, size_t n)
{
    const uint8_t *p = (const uint8_t *)data;
    if (h == 0) {
        h = 2166136261u;
    }
    for (size_t i = 0; i < n; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

/* ---- Widget helpers -------------------------------------------------------------------- */
int ui_text_width(const lv_font_t *font, const char *text)
{
    lv_point_t sz;
    lv_text_get_size(&sz, text, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return sz.x;
}

static lv_obj_t *plain(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *o = ui_obj(parent);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    return o;
}

lv_obj_t *ui_text(lv_obj_t *parent, const lv_font_t *font, lv_color_t col, lv_text_align_t align,
                  int x, int baseline, int w, const char *text)
{
    lv_obj_t *l = ui_label(parent, font, col, text);
    int top = baseline - (font->line_height - font->base_line);
    if (align == LV_TEXT_ALIGN_LEFT && w == 0) {
        lv_obj_set_pos(l, x, top);
        return l;
    }
    if (w == 0) {
        w = 600;
    }
    lv_label_set_long_mode(l, LV_LABEL_LONG_CLIP);
    lv_obj_set_width(l, w);
    lv_obj_set_style_text_align(l, align, 0);
    int left = align == LV_TEXT_ALIGN_RIGHT ? x - w : align == LV_TEXT_ALIGN_CENTER ? x - w / 2 : x;
    lv_obj_set_pos(l, left, top);
    return l;
}

void ui_set_text(lv_obj_t *label, const char *text)
{
    if (strcmp(lv_label_get_text(label), text) != 0) {
        lv_label_set_text(label, text);
    }
}

void ui_set_color(lv_obj_t *obj, lv_color_t col)
{
    lv_color_t cur = lv_obj_get_style_text_color(obj, LV_PART_MAIN);
    if (!lv_color_eq(cur, col)) {
        lv_obj_set_style_text_color(obj, col, 0);
    }
}

void ui_box_style(lv_obj_t *box, bool has_bg, lv_color_t bg, int border_w, lv_color_t border)
{
    lv_obj_set_style_bg_opa(box, has_bg ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_color(box, bg, 0);
    lv_obj_set_style_border_width(box, border_w, 0);
    lv_obj_set_style_border_color(box, border, 0);
    lv_obj_set_style_border_opa(box, LV_OPA_COVER, 0);
}

lv_obj_t *ui_box(lv_obj_t *parent, int x, int y, int w, int h, int radius, bool has_bg, lv_color_t bg,
                 int border_w, lv_color_t border)
{
    lv_obj_t *o = plain(parent, x, y, w, h);
    lv_obj_set_style_radius(o, radius, 0);
    ui_box_style(o, has_bg, bg, border_w, border);
    return o;
}

void ui_btn_set(lv_obj_t *b, ui_btn_kind_t kind, bool enabled)
{
    lv_obj_t *l = lv_obj_get_child(b, 0);
    lv_color_t bg = UI_COL_BG, fg = UI_COL_WHITE, bd = UI_COL_LGREY;
    bool has_bg = false;
    int bw = 2;
    if (!enabled) {
        has_bg = true;
        bg = lv_color_hex(0x1A1A1A);
        fg = UI_COL_GREY;
        bd = UI_COL_DGREY;
    } else {
        switch (kind) {
        case UI_BTN_PRIMARY: has_bg = true; bg = UI_COL_PLUG; fg = UI_COL_BG; bd = UI_COL_PLUG; break;
        case UI_BTN_OUTLINE: break;
        case UI_BTN_DIM:     bd = UI_COL_DGREY; break;
        case UI_BTN_QUIET:   bd = UI_COL_DGREY; fg = UI_COL_LGREY; break;
        }
    }
    ui_box_style(b, has_bg, bg, bw, bd);
    lv_obj_set_style_text_color(l, fg, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(b, kind == UI_BTN_PRIMARY && enabled ? UI_COL_PLUG_DIM : lv_color_hex(0x2C2C2C),
                              LV_STATE_PRESSED);
    if (enabled) {
        lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    } else {
        lv_obj_remove_flag(b, LV_OBJ_FLAG_CLICKABLE);
    }
}

lv_obj_t *ui_btn(lv_obj_t *parent, int x, int y, int w, int h, const lv_font_t *font, const char *text,
                 ui_btn_kind_t kind, lv_event_cb_t cb, void *ud)
{
    lv_obj_t *b = ui_button(parent, font, UI_COL_BG, UI_COL_WHITE, text);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_radius(b, 10, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    ui_btn_set(b, kind, true);
    if (cb) {
        lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
    }
    return b;
}

void ui_btn_text(lv_obj_t *btn, const char *text) { ui_set_text(lv_obj_get_child(btn, 0), text); }

/* AUTO / KÄSI */
void ui_seg_create(ui_seg_t *s, lv_obj_t *parent, int x, int y, int w, int h, lv_event_cb_t cb, void *ud)
{
    int half = w / 2;
    s->root = ui_box(parent, x, y, w, h, 10, true, lv_color_hex(0x111111), 2, UI_COL_CARD_LINE);
    static const char *const names[2] = {"AUTO", "K\xC3\x84SI"};
    for (int i = 0; i < 2; i++) {
        lv_obj_t *o = ui_obj(s->root);
        lv_obj_set_pos(o, i == 0 ? 1 : half, 1);
        lv_obj_set_size(o, i == 0 ? half - 1 : w - 2 - half, h - 6);
        lv_obj_set_style_radius(o, 8, 0);
        lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_t *l = ui_label(o, UI_FONT_22, UI_COL_LGREY, names[i]);
        lv_obj_center(l);
        lv_obj_add_event_cb(o, cb, LV_EVENT_CLICKED, ud);
        s->half[i] = o;
    }
    s->sel = -1;
    ui_seg_set(s, 0, true);
}

void ui_seg_set(ui_seg_t *s, int idx, bool enabled)
{
    s->sel = idx;
    for (int i = 0; i < 2; i++) {
        bool on = i == idx;
        lv_obj_t *o = s->half[i];
        lv_obj_set_style_bg_opa(o, on ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_color(o, i == 0 ? UI_COL_PLUG : UI_COL_LGREY, 0);
        lv_obj_set_style_text_color(lv_obj_get_child(o, 0), on ? UI_COL_BG : (enabled ? UI_COL_LGREY : UI_COL_GREY), 0);
        if (enabled) {
            lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
        } else {
            lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
        }
    }
    lv_obj_set_style_opa(s->root, enabled ? LV_OPA_COVER : LV_OPA_50, 0);
}

int ui_seg_event_idx(lv_event_t *e)
{
    lv_obj_t *t = lv_event_get_current_target_obj(e);
    return (int)lv_obj_get_index(t);
}

/* Plug selector */
void ui_sel_create(ui_sel_t *s, lv_obj_t *parent, int x, int y, lv_event_cb_t cb, void *ud)
{
    s->root = plain(parent, x, y, 184, 56);
    s->prev = ui_btn(s->root, 0, 0, 56, 56, UI_FONT_30, "\xE2\x80\xB9", UI_BTN_DIM, cb, ud);
    s->label = ui_text(s->root, UI_FONT_22, UI_COL_WHITE, LV_TEXT_ALIGN_CENTER, 92, 36, 72, "1/1");
    s->next = ui_btn(s->root, 128, 0, 56, 56, UI_FONT_30, "\xE2\x80\xBA", UI_BTN_DIM, cb, ud);
    lv_obj_add_flag(s->root, LV_OBJ_FLAG_HIDDEN);
}

void ui_sel_update(ui_sel_t *s, const app_snapshot_t *snap)
{
    int n = snap->cfg.plug_count;
    if (n < 2) {
        lv_obj_add_flag(s->root, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_remove_flag(s->root, LV_OBJ_FLAG_HIDDEN);
    char b[16];
    snprintf(b, sizeof b, "%d/%d", ui_sel_plug() + 1, n);
    ui_set_text(s->label, b);
}

int ui_sel_event_dir(const ui_sel_t *s, lv_event_t *e)
{
    return lv_event_get_current_target_obj(e) == s->prev ? -1 : 1;
}

/* Draw helpers */
void ui_d_rect(lv_layer_t *l, lv_color_t c, lv_opa_t opa, int x1, int y1, int x2, int y2, int radius)
{
    if (x2 < x1 || y2 < y1) {
        return;
    }
    lv_draw_rect_dsc_t rd;
    lv_draw_rect_dsc_init(&rd);
    rd.bg_color = c;
    rd.bg_opa = opa;
    rd.border_width = 0;
    rd.radius = radius;
    lv_area_t a = {x1, y1, x2, y2};
    lv_draw_rect(l, &rd, &a);
}

void ui_d_frame(lv_layer_t *l, lv_color_t c, int w, int x1, int y1, int x2, int y2, int radius, bool fill_black)
{
    lv_draw_rect_dsc_t rd;
    lv_draw_rect_dsc_init(&rd);
    rd.bg_color = UI_COL_BG;
    rd.bg_opa = fill_black ? LV_OPA_COVER : LV_OPA_TRANSP;
    rd.border_color = c;
    rd.border_width = w;
    rd.border_opa = LV_OPA_COVER;
    rd.radius = radius;
    lv_area_t a = {x1, y1, x2, y2};
    lv_draw_rect(l, &rd, &a);
}

void ui_d_line(lv_layer_t *l, lv_color_t c, int w, int x1, int y1, int x2, int y2, int dash, int gap)
{
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.color = c;
    d.width = w;
    d.p1.x = x1;
    d.p1.y = y1;
    d.p2.x = x2;
    d.p2.y = y2;
    d.dash_width = dash;
    d.dash_gap = gap;
    lv_draw_line(l, &d);
}

void ui_d_text(lv_layer_t *l, const lv_font_t *f, lv_color_t c, lv_text_align_t al, int x, int baseline,
               int w, const char *s)
{
    lv_draw_label_dsc_t ld;
    lv_draw_label_dsc_init(&ld);
    ld.font = f;
    ld.color = c;
    ld.align = al;
    ld.text = s;
    ld.text_local = 1;
    int top = baseline - (f->line_height - f->base_line);
    int left = al == LV_TEXT_ALIGN_RIGHT ? x - w : al == LV_TEXT_ALIGN_CENTER ? x - w / 2 : x;
    lv_area_t a = {left, top, left + w - 1, top + f->line_height};
    lv_draw_label(l, &ld, &a);
}

/* ---- Overlay and toast ------------------------------------------------------------------ */
lv_obj_t *ui_overlay_open(void)
{
    ui_overlay_close();
    s_overlay = ui_obj(lv_layer_top());
    lv_obj_set_size(s_overlay, UI_W, UI_H);
    lv_obj_set_pos(s_overlay, 0, 0);
    lv_obj_set_style_bg_color(s_overlay, UI_COL_BG, 0);
    lv_obj_set_style_bg_opa(s_overlay, LV_OPA_80, 0);
    lv_obj_add_flag(s_overlay, LV_OBJ_FLAG_CLICKABLE);
    return s_overlay;
}

void ui_overlay_close(void)
{
    if (s_overlay) {
        lv_obj_delete(s_overlay);
        s_overlay = NULL;
    }
}

bool ui_overlay_is_open(void) { return s_overlay != NULL; }

static void toast_hide(lv_timer_t *t)
{
    lv_obj_add_flag(s_toast, LV_OBJ_FLAG_HIDDEN);
    lv_timer_pause(t);
}

void ui_toast(const char *text)
{
    lv_label_set_text(s_toast_lbl, text);
    int w = ui_text_width(UI_FONT_22, text) + 48;
    if (w < 200) {
        w = 200;
    }
    lv_obj_set_size(s_toast, w, 50);
    lv_obj_set_pos(s_toast, 512 - w / 2, 470);
    lv_obj_center(s_toast_lbl);
    lv_obj_remove_flag(s_toast, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_toast);
    lv_timer_reset(s_toast_tmr);
    lv_timer_resume(s_toast_tmr);
}

/* ---- Header ------------------------------------------------------------------------------- */
static void header_build(void)
{
    lv_obj_t *scr = lv_screen_active();
    lv_obj_t *t = ui_text(scr, UI_FONT_26, UI_COL_WHITE, LV_TEXT_ALIGN_LEFT, 16, 38, 0, "P\xC3\x96RSSIS\xC3\x84H\xC3\x96");
    int tw = ui_text_width(UI_FONT_26, "P\xC3\x96RSSIS\xC3\x84H\xC3\x96");
    (void)t;
    ui_text(scr, UI_FONT_26, UI_COL_GREY, LV_TEXT_ALIGN_LEFT, 16 + tw + 12, 38, 0, "FI");
    h_time = ui_text(scr, UI_FONT_26, UI_COL_WHITE, LV_TEXT_ALIGN_RIGHT, 1008, 38, 100, "");
    h_chip = ui_text(scr, UI_FONT_18, UI_COL_GREY, LV_TEXT_ALIGN_RIGHT, 884, 37, 360, "");
    h_dot = ui_box(scr, 0, 25, 12, 12, 6, true, UI_COL_OFF, 0, UI_COL_OFF);
    h_mode = ui_text(scr, UI_FONT_14, UI_COL_GREY, LV_TEXT_ALIGN_RIGHT, 0, 37, 60, "");
    lv_obj_t *line = plain(scr, 0, 56, 1024, 2);
    lv_obj_set_style_bg_color(line, UI_COL_LINE, 0);
    lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);
}

static void header_update(const app_snapshot_t *s)
{
    char b[48];
    if (s->time_valid) {
        ui_fmt_hhmm(b, sizeof b, s->now);
    } else {
        b[0] = 0;
    }
    ui_set_text(h_time, b);

    const char *chip = "";
    lv_color_t col = UI_COL_GREY, dot = UI_COL_OFF;
    bool show_dot = true;
    const char *mode = "";
    if (s->setup_mode) {
        chip = "ASETUSTILA";
        col = UI_COL_AMBER;
        show_dot = false;
    } else {
        int i = ui_sel_plug();
        ui_plug_state_t ps = ui_plug_state(s, i);
        switch (ps) {
        case UI_PS_NONE:
            chip = "Ei pistorasioita";
            show_dot = false;
            break;
        case UI_PS_UNKNOWN:
            chip = "Shelly: haetaan\xE2\x80\xA6";
            break;
        case UI_PS_OFFLINE:
            chip = "Shelly: ei yhteytt\xC3\xA4";
            col = UI_COL_ERR;
            dot = UI_COL_ERR;
            break;
        case UI_PS_ON: {
            float w = s->plug[i].st.power_w;
            char n[16];
            ui_fmt_int(n, sizeof n, isnan(w) ? 0 : (int)(w + 0.5f));
            snprintf(b + 0, sizeof b, "P\xC3\x84\xC3\x84LL\xC3\x84 %s W", n);
            chip = b;
            col = UI_COL_PLUG;
            dot = UI_COL_PLUG;
            break;
        }
        case UI_PS_OFF:
            chip = "POIS";
            break;
        }
        if (ps == UI_PS_ON || ps == UI_PS_OFF) {
            mode = s->cfg.plug[i].mode == CTL_MODE_AUTO ? "AUTO" : "K\xC3\x84SI";
        }
    }
    ui_set_text(h_chip, chip);
    ui_set_color(h_chip, col);
    int right = 884;
    int w = ui_text_width(UI_FONT_18, chip);
    if (show_dot) {
        lv_obj_remove_flag(h_dot, LV_OBJ_FLAG_HIDDEN);
        int dx = right - w - 12 - 6;
        lv_obj_set_x(h_dot, dx - 6);
        lv_obj_set_style_bg_color(h_dot, dot, 0);
        ui_set_text(h_mode, mode);
        lv_obj_set_x(h_mode, dx - 14 - 60 - 6);
    } else {
        lv_obj_add_flag(h_dot, LV_OBJ_FLAG_HIDDEN);
        ui_set_text(h_mode, "");
    }
}

/* ---- Tab bar ------------------------------------------------------------------------------- */
static void tab_cb(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i == UI_PAGE_SETTINGS && s_page == UI_PAGE_SETTINGS) {
        return;
    }
    ui_show_page(i);
}

static void tabs_build(lv_obj_t *parent)
{
    static const char *const names[3] = {"Hinnat", "Pistorasiat", "Asetukset"};
    lv_obj_t *bar = plain(parent, 0, 540, 1024, 60);
    lv_obj_set_style_bg_color(bar, lv_color_hex(0x0B0B0B), 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_t *line = plain(bar, 0, 0, 1024, 2);
    lv_obj_set_style_bg_color(line, UI_COL_LINE, 0);
    lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);
    for (int i = 0; i < 3; i++) {
        int x0 = i * 1024 / 3, x1 = (i + 1) * 1024 / 3;
        lv_obj_t *t = plain(bar, x0, 0, x1 - x0, 60);
        lv_obj_add_flag(t, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(t, tab_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        s_tab[i] = t;
        s_tab_ind[i] = ui_box(t, 24, 0, x1 - x0 - 48, 4, 0, true, UI_COL_PLUG, 0, UI_COL_PLUG);
        s_tab_lbl[i] = ui_text(t, UI_FONT_22, UI_COL_GREY, LV_TEXT_ALIGN_CENTER, (x1 - x0) / 2, 38, x1 - x0, names[i]);
    }
}

static void tabs_update(void)
{
    for (int i = 0; i < 3; i++) {
        bool act = i == s_page;
        ui_set_color(s_tab_lbl[i], act ? UI_COL_WHITE : UI_COL_GREY);
        if (act) {
            lv_obj_remove_flag(s_tab_ind[i], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_tab_ind[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
}

static void page_update(int page, bool force)
{
    switch (page) {
    case UI_PAGE_PRICES:   ui_prices_update(&s_snap, force); break;
    case UI_PAGE_PLUGS:    ui_plugs_update(&s_snap, force); break;
    case UI_PAGE_SETTINGS: ui_settings_update(&s_snap, force); break;
    default: break;
    }
}

void ui_show_page(int page)
{
    if (page < 0 || page > 2) {
        page = UI_PAGE_PRICES;
    }
    ui_overlay_close();
    if (page == UI_PAGE_SETTINGS && s_page != UI_PAGE_SETTINGS) {
        ui_settings_open();
    }
    s_page = page;
    for (int i = 0; i < 3; i++) {
        if (i == page) {
            lv_obj_remove_flag(s_pages[i], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_pages[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
    tabs_update();
    header_update(&s_snap);
    page_update(page, true);
    if (!s_restoring) {
        app_set_ui_page((uint8_t)page);
    }
}

/* ---- Snapshot polling ------------------------------------------------------------------------ */
static void set_view(view_t v)
{
    if (v == s_view) {
        return;
    }
    s_view = v;
    ui_overlay_close();
    if (v == VIEW_MAIN) lv_obj_remove_flag(s_main, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(s_main, LV_OBJ_FLAG_HIDDEN);
    if (v == VIEW_SETUP) lv_obj_remove_flag(s_setup, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(s_setup, LV_OBJ_FLAG_HIDDEN);
    if (v == VIEW_SPLASH) lv_obj_remove_flag(s_splash, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(s_splash, LV_OBJ_FLAG_HIDDEN);
    if (v == VIEW_MAIN) {
        s_page = -1;
        ui_show_page(s_snap.cfg.ui_page <= UI_PAGE_SETTINGS ? s_snap.cfg.ui_page : UI_PAGE_PRICES);
    }
}

static void poll(lv_timer_t *t)
{
    (void)t;
    app_get_snapshot(&s_snap);
    const app_snapshot_t *s = &s_snap;

    if (!s_booted) {
        float p;
        if (s->time_valid && pr_price_at(&s->prices, s->now, &p)) {
            s_booted = true;
        } else if ((int64_t)(esp_timer_get_time() / 1000) - s_start_ms > SPLASH_GIVE_UP_MS) {
            s_booted = true;   /* always: Asetukset -> Asetustila must be reachable, also with 0 plugs */
        }
    }
    view_t v = s->setup_mode ? VIEW_SETUP : (s_booted ? VIEW_MAIN : VIEW_SPLASH);
    bool changed = v != s_view;
    if (changed) {
        s_restoring = true;     /* restoring the stored tab must not write it back */
        set_view(v);
        s_restoring = false;
    }
    bool in_night = false;
    if (s->time_valid && s->cfg.disp.night) {
        struct tm lt;
        ui_local_tm(s->now, &lt);
        in_night = set_disp_is_night(&s->cfg.disp, lt.tm_hour * 60 + lt.tm_min);
    }
    ui_screen_set_night_window(in_night);
    header_update(s);
    switch (v) {
    case VIEW_MAIN:   page_update(s_page, false); break;
    case VIEW_SETUP:  ui_setup_update(s, changed); break;
    case VIEW_SPLASH: ui_splash_update(s, changed); break;
    }
}

/* ---- Build ----------------------------------------------------------------------------------- */
void ui_app_build(void)
{
    lv_obj_t *scr = lv_screen_active();
    ui_theme_init();
    s_start_ms = (int64_t)(esp_timer_get_time() / 1000);

    header_build();

    s_main = plain(scr, 0, 0, UI_W, UI_H);
    for (int i = 0; i < 3; i++) {
        s_pages[i] = plain(s_main, 0, 0, UI_W, 540);
    }
    ui_prices_build(s_pages[UI_PAGE_PRICES]);
    ui_plugs_build(s_pages[UI_PAGE_PLUGS]);
    ui_settings_build(s_pages[UI_PAGE_SETTINGS]);
    tabs_build(s_main);

    s_setup = plain(scr, 0, 58, UI_W, UI_H - 58);
    ui_setup_build(s_setup);
    s_splash = plain(scr, 0, 58, UI_W, UI_H - 58);
    ui_splash_build(s_splash);

    s_toast = ui_box(lv_layer_top(), 412, 470, 200, 50, 10, true, UI_COL_PLUG, 0, UI_COL_PLUG);
    s_toast_lbl = ui_label(s_toast, UI_FONT_22, UI_COL_BG, "");
    lv_obj_center(s_toast_lbl);
    lv_obj_add_flag(s_toast, LV_OBJ_FLAG_HIDDEN);
    s_toast_tmr = lv_timer_create(toast_hide, 1800, NULL);
    lv_timer_pause(s_toast_tmr);

    lv_obj_add_flag(s_main, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_setup, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_splash, LV_OBJ_FLAG_HIDDEN);

    lv_timer_t *t = lv_timer_create(poll, 1000, NULL);
    poll(t);
}
