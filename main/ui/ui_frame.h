/* UI frame (T7): header bar, tab bar, page switching, toast, overlay helper, snapshot polling and the
 * small widget/format helpers shared by the pages. Everything here runs in the UI task (ui_start's
 * build callback and LVGL timers/events), i.e. with the UI lock held.
 *
 * T9 passes ui_app_build to ui_start(). */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <time.h>

#include "lvgl.h"

#include "app.h"
#include "ui_core.h"
#include "ui_theme.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UI_PAGE_PRICES   0
#define UI_PAGE_PLUGS    1
#define UI_PAGE_SETTINGS 2

/** Build the whole UI (header, tabs, pages, setup-mode screen, splash). Pass to ui_start(). */
void ui_app_build(void);

/* ---- Frame state (UI task only) --------------------------------------------- */
/** Latest snapshot (static PSRAM buffer, refreshed at most once per second). */
const app_snapshot_t *ui_snap(void);
/** Selected plug index for the Hinnat chart and Asetukset, always < plug_count (0 if none). */
int  ui_sel_plug(void);
void ui_set_sel_plug(int i);
void ui_show_page(int page);
int  ui_cur_page(void);
/** Short confirmation pill above the tab bar (about 1.8 s). */
void ui_toast(const char *text);
/** Full-screen dimmed overlay on lv_layer_top (blocks taps below). Replaces an open one. */
lv_obj_t *ui_overlay_open(void);
void      ui_overlay_close(void);
bool      ui_overlay_is_open(void);

/* ---- Plug state ------------------------------------------------------------- */
typedef enum { UI_PS_NONE, UI_PS_UNKNOWN, UI_PS_OFFLINE, UI_PS_OFF, UI_PS_ON } ui_plug_state_t;
ui_plug_state_t ui_plug_state(const app_snapshot_t *s, int i);
/** Scratch plan buffer (PR_MAX_SLOTS entries, PSRAM). Fill with ctl_plan, use at once. */
int8_t *ui_plan_buf(void);

/* ---- Time and number format (Finnish) ----------------------------------------- */
void ui_local_tm(ps_utc_t t, struct tm *out);
/** Local midnight (UTC seconds) of the day `day_offset` days after the local day of `now`. */
ps_utc_t ui_local_midnight(ps_utc_t now, int day_offset);
void ui_fmt_hhmm(char *buf, size_t cap, ps_utc_t t);        /* "20:45" */
void ui_fmt_price(char *buf, size_t cap, float v);          /* "9,02" */
void ui_fmt_1(char *buf, size_t cap, float v);              /* "10,5" */
void ui_fmt_int(char *buf, size_t cap, int v);              /* "1 205" (NBSP thousands) */
/** "huom 01:30" when t is on a later local day than now, else "klo 01:30". */
void ui_fmt_when(char *buf, size_t cap, ps_utc_t t, ps_utc_t now);

/* ---- Widget helpers ----------------------------------------------------------- */
int ui_text_width(const lv_font_t *font, const char *text);
/**
 * Label whose text baseline is at y `baseline`. align LEFT: x = left edge; RIGHT: x = right edge;
 * CENTER: x = centre. w = box width (0 = LEFT: content, else a sensible default of 600 px).
 */
lv_obj_t *ui_text(lv_obj_t *parent, const lv_font_t *font, lv_color_t col, lv_text_align_t align,
                  int x, int baseline, int w, const char *text);
/** Move a label made with ui_text so that its baseline is `baseline` (after a font change). */
void ui_set_text(lv_obj_t *label, const char *text);   /* only touches LVGL if the text differs */
void ui_set_color(lv_obj_t *obj, lv_color_t col);      /* label colour, only if different */
/** Rounded rectangle, not clickable. bg/border NULL-like via opa: pass has_bg / border_w == 0. */
lv_obj_t *ui_box(lv_obj_t *parent, int x, int y, int w, int h, int radius, bool has_bg, lv_color_t bg,
                 int border_w, lv_color_t border);
void ui_box_style(lv_obj_t *box, bool has_bg, lv_color_t bg, int border_w, lv_color_t border);

typedef enum { UI_BTN_PRIMARY, UI_BTN_OUTLINE, UI_BTN_DIM, UI_BTN_QUIET } ui_btn_kind_t;
lv_obj_t *ui_btn(lv_obj_t *parent, int x, int y, int w, int h, const lv_font_t *font, const char *text,
                 ui_btn_kind_t kind, lv_event_cb_t cb, void *ud);
void ui_btn_set(lv_obj_t *btn, ui_btn_kind_t kind, bool enabled);
void ui_btn_text(lv_obj_t *btn, const char *text);

/** AUTO / KÄSI segmented control (index 0 = AUTO, 1 = KÄSI). */
typedef struct {
    lv_obj_t *root;
    lv_obj_t *half[2];
    int       sel;
} ui_seg_t;
void ui_seg_create(ui_seg_t *s, lv_obj_t *parent, int x, int y, int w, int h, lv_event_cb_t cb, void *ud);
void ui_seg_set(ui_seg_t *s, int idx, bool enabled);
/** Index of the half that raised the (CLICKED) event. */
int  ui_seg_event_idx(lv_event_t *e);

/** Selector "‹ 1/3 ›" (two 56 px buttons and the counter), hidden with fewer than 2 plugs. */
typedef struct {
    lv_obj_t *root, *prev, *next, *label;
} ui_sel_t;
void ui_sel_create(ui_sel_t *s, lv_obj_t *parent, int x, int y, lv_event_cb_t cb, void *ud);
void ui_sel_update(ui_sel_t *s, const app_snapshot_t *snap);
/** -1 for "‹", +1 for "›" from the CLICKED event. */
int  ui_sel_event_dir(const ui_sel_t *s, lv_event_t *e);

/* Draw helpers for the custom-drawn charts (layer from lv_event_get_layer). */
void ui_d_rect(lv_layer_t *l, lv_color_t c, lv_opa_t opa, int x1, int y1, int x2, int y2, int radius);
void ui_d_frame(lv_layer_t *l, lv_color_t c, int w, int x1, int y1, int x2, int y2, int radius, bool fill_black);
void ui_d_line(lv_layer_t *l, lv_color_t c, int w, int x1, int y1, int x2, int y2, int dash, int gap);
void ui_d_text(lv_layer_t *l, const lv_font_t *f, lv_color_t c, lv_text_align_t al, int x, int baseline,
               int w, const char *s);
uint32_t ui_hash(uint32_t h, const void *data, size_t n);   /* FNV-1a, continue with h */

/* ---- Pages (each in its own file) ----------------------------------------------- */
void ui_prices_build(lv_obj_t *parent);
void ui_prices_update(const app_snapshot_t *s, bool force);

void ui_plugs_build(lv_obj_t *parent);
void ui_plugs_update(const app_snapshot_t *s, bool force);

void ui_settings_build(lv_obj_t *parent);
void ui_settings_update(const app_snapshot_t *s, bool force);
void ui_settings_open(void);   /* tab entered: fresh draft from the stored settings */

void ui_setup_build(lv_obj_t *parent);
void ui_setup_update(const app_snapshot_t *s, bool force);

void ui_splash_build(lv_obj_t *parent);
void ui_splash_update(const app_snapshot_t *s, bool force);

#ifdef __cplusplus
}
#endif
