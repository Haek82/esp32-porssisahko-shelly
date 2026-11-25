/* Theme tokens (palette C of docs/ui-mockup.html), fonts and a few shared widget helpers. */
#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Colours (mockup palette C) ------------------------------------------- */
#define UI_COL_BG        lv_color_hex(0x000000)
#define UI_COL_WHITE     lv_color_hex(0xFFFFFF)
#define UI_COL_LGREY     lv_color_hex(0xC6C6C6)
#define UI_COL_GREY      lv_color_hex(0x8A8A8A)
#define UI_COL_DGREY     lv_color_hex(0x3A3A3A)
#define UI_COL_LINE      lv_color_hex(0x2A2A2A)
#define UI_COL_CARD      lv_color_hex(0x101214)
#define UI_COL_CARD_LINE lv_color_hex(0x2C3034)
#define UI_COL_GREEN     lv_color_make(0, 210, 0)
#define UI_COL_AMBER     lv_color_make(220, 180, 0)
#define UI_COL_RED       lv_color_make(220, 30, 0)
#define UI_COL_PURPLE    lv_color_make(150, 0, 200)
#define UI_COL_PLUG      lv_color_hex(0x19C3E6)   /* plug on */
#define UI_COL_PLUG_DIM  lv_color_hex(0x0D5E70)
#define UI_COL_OFF       lv_color_hex(0x4A4A4A)   /* plug off */
#define UI_COL_ERR       lv_color_hex(0xFF5A3C)
#define UI_COL_YELLOW    lv_color_hex(0xFFE000)

/* ---- Fonts (main/ui/fonts, Inter SemiBold; see fonts/README.md) -------------- */
LV_FONT_DECLARE(ps_ui_14)
LV_FONT_DECLARE(ps_ui_16)
LV_FONT_DECLARE(ps_ui_18)
LV_FONT_DECLARE(ps_ui_22)
LV_FONT_DECLARE(ps_ui_26)
LV_FONT_DECLARE(ps_ui_30)
LV_FONT_DECLARE(ps_num_96)   /* 0-9 , . - only */

#define UI_FONT_14   (&ps_ui_14)
#define UI_FONT_16   (&ps_ui_16)
#define UI_FONT_18   (&ps_ui_18)
#define UI_FONT_22   (&ps_ui_22)
#define UI_FONT_26   (&ps_ui_26)
#define UI_FONT_30   (&ps_ui_30)
#define UI_FONT_NUM  (&ps_num_96)

/* ---- Price colour (thresholds of esp32-porssisahko config.h, c/kWh) ---------- */
#define UI_PRICE_LOW        8.0f
#define UI_PRICE_HIGH       13.0f
#define UI_PRICE_VERY_HIGH  20.0f

/** green < 8, amber < 13, red < 20, purple above. */
lv_color_t ui_price_color(float c_per_kwh);

/* ---- Shared styles and constructors (call with ui_lock held) ---------------- */
/** Initialise the styles; the screen background is set black. Call once, from the UI task. */
void ui_theme_init(void);

/** Plain container: transparent, no border/padding, not scrollable. */
lv_obj_t *ui_obj(lv_obj_t *parent);
/** Label with font and colour. */
lv_obj_t *ui_label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, const char *text);
/** Rounded button with a centred label; colours via lv_obj_set_style_bg_color afterwards. */
lv_obj_t *ui_button(lv_obj_t *parent, const lv_font_t *font, lv_color_t bg, lv_color_t fg, const char *text);

#ifdef __cplusplus
}
#endif
