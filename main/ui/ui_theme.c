/* Theme: colours/fonts live in ui_theme.h; this file builds the shared styles and constructors.
 * LVGL's default theme is off (sdkconfig.defaults), so widgets start without padding, borders or shadows. */
#include "ui_theme.h"

static lv_style_t s_base;
static lv_style_t s_btn;
static bool s_inited;

lv_color_t ui_price_color(float c)
{
    if (c < UI_PRICE_LOW) {
        return UI_COL_GREEN;
    }
    if (c < UI_PRICE_HIGH) {
        return UI_COL_AMBER;
    }
    if (c < UI_PRICE_VERY_HIGH) {
        return UI_COL_RED;
    }
    return UI_COL_PURPLE;
}

void ui_theme_init(void)
{
    if (s_inited) {
        return;
    }
    s_inited = true;

    lv_style_init(&s_base);
    lv_style_set_bg_opa(&s_base, LV_OPA_TRANSP);
    lv_style_set_border_width(&s_base, 0);
    lv_style_set_outline_width(&s_base, 0);
    lv_style_set_shadow_width(&s_base, 0);
    lv_style_set_radius(&s_base, 0);
    lv_style_set_pad_all(&s_base, 0);
    lv_style_set_pad_row(&s_base, 0);
    lv_style_set_pad_column(&s_base, 0);

    lv_style_init(&s_btn);
    lv_style_set_bg_opa(&s_btn, LV_OPA_COVER);
    lv_style_set_radius(&s_btn, 10);
    lv_style_set_border_width(&s_btn, 0);
    lv_style_set_shadow_width(&s_btn, 0);
    lv_style_set_pad_hor(&s_btn, 20);
    lv_style_set_pad_ver(&s_btn, 10);

    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, UI_COL_BG, 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
}

lv_obj_t *ui_obj(lv_obj_t *parent)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_add_style(o, &s_base, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

lv_obj_t *ui_label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, const char *text)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, text ? text : "");
    return l;
}

lv_obj_t *ui_button(lv_obj_t *parent, const lv_font_t *font, lv_color_t bg, lv_color_t fg, const char *text)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_add_style(b, &s_btn, 0);
    lv_obj_set_style_bg_color(b, bg, 0);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *l = ui_label(b, font, fg, text);
    lv_obj_center(l);
    return b;
}
