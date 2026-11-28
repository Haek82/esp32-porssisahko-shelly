/* Pistorasiat: one big plug card (mockup) or a 2x2 grid of compact cards, plus the "add" placeholder. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "esp_attr.h"
#include "ui_frame.h"

typedef struct {
    lv_obj_t *box;
    lv_obj_t *name, *model, *state, *power;
    lv_obj_t *sv[4], *sl[4];          /* stats (full card only) */
    lv_obj_t *btn, *next1, *next2, *thr, *over, *err;
    ui_seg_t  seg;
    bool      compact;
    int       idx;
    uint32_t  sig;
} card_t;

static card_t s_full;
static card_t s_cmp[PS_MAX_PLUGS];
static lv_obj_t *s_ph, *s_ph1, *s_ph2;   /* dashed placeholder and its two lines */
static int s_layout = -1;                /* plug_count the layout was made for */

/* ---- Actions ------------------------------------------------------------------------------ */
static void on_switch(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    const app_snapshot_t *s = ui_snap();
    ui_plug_state_t ps = ui_plug_state(s, i);
    if (ps == UI_PS_ON) {
        app_plug_switch(i, false);
    } else if (ps == UI_PS_OFF) {
        app_plug_switch(i, true);
    }
}

static void on_mode(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    const app_snapshot_t *s = ui_snap();
    if (i >= s->cfg.plug_count) {
        return;
    }
    ctl_mode_t m = ui_seg_event_idx(e) == 0 ? CTL_MODE_AUTO : CTL_MODE_MANUAL;
    if (m != s->cfg.plug[i].mode) {
        app_plug_set_control(i, m, s->cfg.plug[i].thr);
    }
}

static void on_card(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    ui_set_sel_plug(i);
    ui_plugs_update(ui_snap(), true);
}

/* ---- Build ------------------------------------------------------------------------------------ */
static void card_build(card_t *c, lv_obj_t *parent, int x, int y, int w, int h, bool compact, int idx)
{
    memset(c, 0, sizeof *c);
    c->compact = compact;
    c->idx = idx;
    c->sig = 0;
    void *ud = (void *)(intptr_t)idx;
    c->box = ui_box(parent, x, y, w, h, 14, true, UI_COL_CARD, 2, UI_COL_CARD_LINE);
    lv_obj_t *b = c->box;
    const int p = 18;
    if (!compact) {
        c->name = ui_text(b, UI_FONT_22, UI_COL_WHITE, LV_TEXT_ALIGN_LEFT, p, 36, 0, "");
        c->model = ui_text(b, UI_FONT_14, UI_COL_GREY, LV_TEXT_ALIGN_LEFT, p, 60, 0, "");
        c->state = ui_text(b, UI_FONT_30, UI_COL_GREY, LV_TEXT_ALIGN_LEFT, p, 112, 300, "");
        c->power = ui_text(b, UI_FONT_30, UI_COL_WHITE, LV_TEXT_ALIGN_RIGHT, w - p, 112, 220, "");
        int cw = (w - 2 * p - 4) / 4;
        for (int k = 0; k < 4; k++) {
            c->sv[k] = ui_text(b, UI_FONT_18, UI_COL_WHITE, LV_TEXT_ALIGN_LEFT, p + k * cw, 146, cw, "");
            c->sl[k] = ui_text(b, UI_FONT_14, UI_COL_GREY, LV_TEXT_ALIGN_LEFT, p + k * cw, 166, cw, "");
        }
        c->btn = ui_btn(b, p, 188, w - 2 * p, 78, UI_FONT_30, "SAMMUTA", UI_BTN_OUTLINE, on_switch, ud);
        ui_seg_create(&c->seg, b, p, 284, w - 2 * p, 56, on_mode, ud);
        c->next1 = ui_text(b, UI_FONT_18, UI_COL_WHITE, LV_TEXT_ALIGN_LEFT, p, 368, 300, "");
        c->next2 = ui_text(b, UI_FONT_16, UI_COL_GREY, LV_TEXT_ALIGN_RIGHT, w - p, 368, 220, "");
        c->thr = ui_text(b, UI_FONT_16, UI_COL_LGREY, LV_TEXT_ALIGN_LEFT, p, 396, 260, "");
        c->over = ui_text(b, UI_FONT_14, UI_COL_YELLOW, LV_TEXT_ALIGN_RIGHT, w - p, 396, 270, "");
        c->err = ui_text(b, UI_FONT_16, UI_COL_ERR, LV_TEXT_ALIGN_LEFT, p, 436, w - 2 * p, "");
    } else {
        lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(b, on_card, LV_EVENT_CLICKED, ud);
        c->name = ui_text(b, UI_FONT_22, UI_COL_WHITE, LV_TEXT_ALIGN_LEFT, p, 34, 250, "");
        c->model = ui_text(b, UI_FONT_14, UI_COL_GREY, LV_TEXT_ALIGN_LEFT, p, 54, 250, "");
        c->state = ui_text(b, UI_FONT_26, UI_COL_GREY, LV_TEXT_ALIGN_RIGHT, w - p, 34, 220, "");
        c->power = ui_text(b, UI_FONT_16, UI_COL_WHITE, LV_TEXT_ALIGN_RIGHT, w - p, 56, 220, "");
        c->next1 = ui_text(b, UI_FONT_16, UI_COL_WHITE, LV_TEXT_ALIGN_LEFT, p, 92, w - 2 * p, "");
        c->thr = ui_text(b, UI_FONT_14, UI_COL_LGREY, LV_TEXT_ALIGN_LEFT, p, 118, 230, "");
        c->over = ui_text(b, UI_FONT_14, UI_COL_YELLOW, LV_TEXT_ALIGN_RIGHT, w - p, 118, 240, "");
        c->err = ui_text(b, UI_FONT_14, UI_COL_ERR, LV_TEXT_ALIGN_LEFT, p, 118, w - 2 * p, "");
        c->btn = ui_btn(b, p, 138, 216, 56, UI_FONT_22, "SAMMUTA", UI_BTN_OUTLINE, on_switch, ud);
        ui_seg_create(&c->seg, b, p + 232, 138, w - 2 * p - 232, 56, on_mode, ud);
    }
    lv_obj_add_flag(b, LV_OBJ_FLAG_HIDDEN);
}

void ui_plugs_build(lv_obj_t *parent)
{
    card_build(&s_full, parent, 16, 72, 560, 456, false, 0);
    for (int i = 0; i < PS_MAX_PLUGS; i++) {
        card_build(&s_cmp[i], parent, 16 + (i % 2) * 504, 72 + (i / 2) * 234, 488, 222, true, i);
    }
    s_ph = ui_box(parent, 592, 72, 416, 456, 14, false, UI_COL_BG, 2, lv_color_hex(0x333333));
    lv_obj_set_style_border_side(s_ph, LV_BORDER_SIDE_FULL, 0);
    s_ph1 = ui_text(s_ph, UI_FONT_22, UI_COL_DGREY, LV_TEXT_ALIGN_CENTER, 208, 220, 400, "Lisää pistorasioita");
    s_ph2 = ui_text(s_ph, UI_FONT_16, UI_COL_DGREY, LV_TEXT_ALIGN_CENTER, 208, 248, 400, "asetussivulla, enintään 4");
}

/* ---- Update --------------------------------------------------------------------------------------- */
static void fmt_or_dash(char *b, size_t cap, float v, const char *fmt, float scale, bool comma_dec)
{
    if (isnan(v)) {
        snprintf(b, cap, "–");
        return;
    }
    snprintf(b, cap, fmt, (double)(v * scale));
    if (comma_dec) {
        for (char *c = b; *c; c++) {
            if (*c == '.') {
                *c = ',';
            }
        }
    }
}

/* Next-switch texts into l1 / l2. Returns true when AUTO is suspended (no clock / no price for
 * now): the controller then sends nothing and the plug keeps its state (owner decision), which the
 * card says instead of a next-switch time. */
static bool next_text(const app_snapshot_t *s, int i, char *l1, size_t n1, char *l2, size_t n2)
{
    const set_plug_t *cp = &s->cfg.plug[i];
    ui_plug_state_t ps = ui_plug_state(s, i);
    l2[0] = 0;
    if (cp->mode != CTL_MODE_AUTO) {
        snprintf(l1, n1, "Käsiohjaus");
        snprintf(l2, n2, "ei automaattisia kytkentöjä");
        return false;
    }
    float price;
    if (!s->time_valid) {
        snprintf(l1, n1, "AUTO keskeytetty: ei kelloa");
        snprintf(l2, n2, "tila pysyy ennallaan");
        return true;
    }
    if (!pr_price_at(&s->prices, s->now, &price)) {
        snprintf(l1, n1, "AUTO keskeytetty: ei hintaa");
        snprintf(l2, n2, "tila pysyy ennallaan");
        return true;
    }
    if (ps != UI_PS_ON && ps != UI_PS_OFF) {
        snprintf(l1, n1, "Seuraava: –");
        snprintf(l2, n2, "pistorasian tila ei tiedossa");
        return false;
    }
    int8_t *pl = ui_plan_buf();
    ctl_plan(cp->mode, &cp->thr, &s->plug[i].ctl, ps == UI_PS_ON, &s->prices, s->now, pl);
    ctl_next_t nx = ctl_next_switch(&s->prices, pl, s->now);
    if (!nx.found) {
        snprintf(l1, n1, "Seuraava: ei muutosta");
        snprintf(l2, n2, "tunnettujen hintojen aikana");
        return false;
    }
    char w[16], pr[16];
    ui_fmt_when(w, sizeof w, nx.at, s->now);
    ui_fmt_price(pr, sizeof pr, nx.price);
    snprintf(l1, n1, "Seuraava: %s %s", nx.on ? "PÄÄLLE" : "POIS", w);
    snprintf(l2, n2, "hinta %s c", pr);
    return false;
}

static void card_update(card_t *c, const app_snapshot_t *s, bool force)
{
    const int i = c->idx;
    uint32_t sig = ui_hash(0, &s->plug[i], sizeof s->plug[i]);
    sig = ui_hash(sig, &s->cfg.plug[i], sizeof s->cfg.plug[i]);
    int64_t minute = s->now / 60;
    sig = ui_hash(sig, &minute, sizeof minute);
    sig = ui_hash(sig, &s->prices_at, sizeof s->prices_at);
    sig = ui_hash(sig, &s->prices.n, sizeof s->prices.n);
    sig = ui_hash(sig, &s->time_valid, sizeof s->time_valid);
    int sel = (s->cfg.plug_count > 1 && ui_sel_plug() == i);
    sig = ui_hash(sig, &sel, sizeof sel);
    if (!force && sig == c->sig) {
        return;
    }
    c->sig = sig;

    const app_plug_rt_t *rt = &s->plug[i];
    const set_plug_t *cp = &s->cfg.plug[i];
    ui_plug_state_t ps = ui_plug_state(s, i);
    bool known = ps == UI_PS_ON || ps == UI_PS_OFF;
    bool on = ps == UI_PS_ON;
    char b[64], b2[48];

    ui_set_text(c->name, cp->name);
    snprintf(b, sizeof b, "%s%sShelly Cloud", rt->st.model, rt->st.model[0] ? " · " : "");
    ui_set_text(c->model, b);

    /* state + power */
    const char *st = "";
    lv_color_t sc = UI_COL_GREY;
    switch (ps) {
    case UI_PS_ON:      st = "PÄÄLLÄ"; sc = UI_COL_PLUG; break;
    case UI_PS_OFF:     st = "POIS"; break;
    case UI_PS_OFFLINE: st = "EI YHTEYTTÄ"; sc = UI_COL_ERR; break;
    default:            st = "HAETAAN…"; break;
    }
    ui_set_text(c->state, st);
    ui_set_color(c->state, sc);
    if (known) {
        if (isnan(rt->st.power_w)) {
            snprintf(b, sizeof b, "– W");
        } else {
            ui_fmt_int(b2, sizeof b2, (int)(rt->st.power_w + 0.5f));
            snprintf(b, sizeof b, "%s W", b2);
        }
    } else {
        b[0] = 0;
    }
    ui_set_text(c->power, b);

    if (!c->compact) {
        char v[24];
        static const char *const lab[4] = {"energia", "jännite", "virta", "lämpö"};
        for (int k = 0; k < 4; k++) {
            v[0] = 0;
            if (known) {
                switch (k) {
                case 0: fmt_or_dash(v, sizeof v, rt->st.energy_wh, "%.1f kWh", 0.001f, true); break;
                case 1: fmt_or_dash(v, sizeof v, rt->st.voltage_v, "%.0f V", 1.0f, false); break;
                case 2: fmt_or_dash(v, sizeof v, rt->st.current_a, "%.2f A", 1.0f, true); break;
                default: fmt_or_dash(v, sizeof v, rt->st.temp_c, "%.0f °C", 1.0f, false); break;
                }
            }
            ui_set_text(c->sv[k], v);
            ui_set_text(c->sl[k], known ? lab[k] : "");
        }
        lv_obj_set_style_border_color(c->box, on ? UI_COL_PLUG_DIM : UI_COL_CARD_LINE, 0);
    } else {
        lv_obj_set_style_border_color(c->box, sel ? UI_COL_PLUG : (on ? UI_COL_PLUG_DIM : UI_COL_CARD_LINE), 0);
    }

    /* switch button */
    ui_btn_text(c->btn, on ? "SAMMUTA" : "KÄYNNISTÄ");
    ui_btn_set(c->btn, on ? UI_BTN_OUTLINE : UI_BTN_PRIMARY, known && !rt->cmd_pending);
    ui_seg_set(&c->seg, cp->mode == CTL_MODE_AUTO ? 0 : 1, true);

    /* next switch, thresholds, override, error */
    char l1[64], l2[48];
    bool suspended = next_text(s, i, l1, sizeof l1, l2, sizeof l2);
    ui_set_text(c->next1, l1);
    ui_set_color(c->next1, suspended ? UI_COL_YELLOW : UI_COL_WHITE);
    if (!c->compact) {
        ui_set_text(c->next2, l2);
    }
    bool is_auto = cp->mode == CTL_MODE_AUTO;
    if (is_auto) {
        char lo[16], hi[16];
        ui_fmt_1(lo, sizeof lo, cp->thr.on_below);
        ui_fmt_1(hi, sizeof hi, cp->thr.off_above);
        snprintf(b, sizeof b, c->compact ? "ON ≤ %s c  OFF ≥ %s c" : "ON ≤ %s c    OFF ≥ %s c", lo, hi);
    } else {
        b[0] = 0;
    }
    ui_set_text(c->thr, b);
    bool over = is_auto && rt->ctl.override;
    bool has_err = rt->err[0] != 0 || (ps == UI_PS_OFFLINE && s->shelly_err[0] != 0);
    if (!c->compact) {
        ui_set_text(c->over, over ? "Käsiohjaus voimassa seuraavaan rajaan" : "");
        snprintf(b, sizeof b, "%s", rt->err[0] ? rt->err : s->shelly_err);
        ui_set_text(c->err, has_err ? b : "");
    } else {
        /* one line: error wins over the override note */
        ui_set_text(c->over, over && !has_err ? "Käsiohjaus voimassa" : "");
        snprintf(b, sizeof b, "%s", rt->err[0] ? rt->err : s->shelly_err);
        ui_set_text(c->err, has_err ? b : "");
        if (has_err) {
            ui_set_text(c->thr, "");
        }
    }
}

static void show(lv_obj_t *o, bool v)
{
    if (v) {
        lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    }
}

void ui_plugs_update(const app_snapshot_t *s, bool force)
{
    int n = s->cfg.plug_count;
    if (n > PS_MAX_PLUGS) {
        n = PS_MAX_PLUGS;
    }
    if (n != s_layout) {
        s_layout = n;
        force = true;
        show(s_full.box, n == 1);
        for (int i = 0; i < PS_MAX_PLUGS; i++) {
            show(s_cmp[i].box, n >= 2 && i < n);
        }
        int px = 592, py = 72, pw = 416, ph = 456;
        const char *t1 = "Lisää pistorasioita", *t2 = "asetussivulla, enintään 4";
        if (n == 0) {
            px = 232;
            pw = 560;
            t1 = "Ei pistorasioita";
            t2 = "Lisää pistorasioita asetussivulla";
        } else if (n >= 2) {
            px = 16 + (n % 2) * 504;
            py = 72 + (n / 2) * 234;
            pw = 488;
            ph = 222;
        }
        lv_obj_set_pos(s_ph, px, py);
        lv_obj_set_size(s_ph, pw, ph);
        lv_label_set_text(s_ph1, t1);
        lv_label_set_text(s_ph2, t2);
        show(s_ph, n < PS_MAX_PLUGS);
        lv_obj_set_x(s_ph1, pw / 2 - 200);
        lv_obj_set_y(s_ph1, ph / 2 - 24);
        lv_obj_set_x(s_ph2, pw / 2 - 200);
        lv_obj_set_y(s_ph2, ph / 2 + 6);
    }
    if (n == 1) {
        card_update(&s_full, s, force);
    }
    for (int i = 0; n >= 2 && i < n; i++) {
        card_update(&s_cmp[i], s, force);
    }
}
