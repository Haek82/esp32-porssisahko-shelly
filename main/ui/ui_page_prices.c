/* Hinnat: big current price, hourly bar chart (today + tomorrow), thresholds, 15-min plan strip. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "esp_attr.h"
#include "ui_frame.h"

/* Chart geometry (mockup): bars area 56,222 952x228, plan strip below, labels below that. */
#define CH_X 56
#define CH_Y 222
#define CH_W 952
#define CH_H 228
#define OBJ_Y 206                 /* chart object: from here to the tab bar */
#define SEL_MS 3000
#define MAX_COLS 50               /* two local days of 25 h (DST end) */

/* Columns are real hours starting at local midnight today: a local day has 23, 24 or 25 of them on
 * DST-change days, so column i starts at m0 + i * 3600 s (Finnish offsets are whole hours) and is
 * labelled with its real local hour. The now-marker and the plan strip are placed by time. */
typedef struct {
    int      hours;               /* columns shown: today, or today + tomorrow */
    int      today;               /* columns of today (23..25); tomorrow starts at this column */
    float    avg[MAX_COLS];       /* hourly mean, NAN = none */
    uint8_t  lab[MAX_COLS];       /* local hour of the column start */
    int      cur_h;               /* current hour column, -1 if outside */
    int      now_min;             /* real minutes since local midnight (marker) */
    float    maxp;
    bool     have_plug, is_auto, plan_known;
    float    low, high;
    int8_t   plan[MAX_COLS * 4];  /* per 15-min slot: -1 none/past, 0 off, 1 on */
    uint8_t  past[MAX_COLS * 4];  /* slot ended before now */
    int      sel;                 /* selected hour column or -1 */
} chart_t;

static chart_t s_cd EXT_RAM_BSS_ATTR;
static uint32_t s_sig;

static lv_obj_t *s_chart;
static lv_obj_t *l_val, *l_unit, *l_when, *l_plug;
static ui_sel_t s_selw;
static lv_timer_t *s_sel_tmr;
static char s_val[16];

/* ---- Chart drawing ---------------------------------------------------------------------- */
static int ys(const chart_t *c, float v)
{
    int y = CH_Y + CH_H - (int)(v / c->maxp * CH_H);
    if (y < CH_Y) {
        y = CH_Y;
    }
    if (y > CH_Y + CH_H) {
        y = CH_Y + CH_H;
    }
    return y;
}

static void chart_draw(lv_event_t *e)
{
    lv_layer_t *l = lv_event_get_layer(e);
    const chart_t *c = &s_cd;
    char b[32];
    const int hours = c->hours;
    if (hours == 0) {
        return;
    }

    /* grid + y labels */
    ui_d_rect(l, lv_color_hex(0x1C1C1C), LV_OPA_COVER, CH_X, ys(c, c->maxp / 2), CH_X + CH_W - 1, ys(c, c->maxp / 2), 0);
    snprintf(b, sizeof b, "%d", (int)lroundf(c->maxp));
    ui_d_text(l, UI_FONT_14, UI_COL_GREY, LV_TEXT_ALIGN_RIGHT, CH_X - 8, CH_Y + 14, 48, b);
    snprintf(b, sizeof b, "%d", (int)lroundf(c->maxp / 2));
    ui_d_text(l, UI_FONT_14, UI_COL_GREY, LV_TEXT_ALIGN_RIGHT, CH_X - 8, ys(c, c->maxp / 2) + 5, 48, b);
    ui_d_text(l, UI_FONT_14, UI_COL_GREY, LV_TEXT_ALIGN_RIGHT, CH_X - 8, CH_Y + CH_H, 48, "0");

    /* bars */
    for (int i = 0; i < hours; i++) {
        float v = c->avg[i];
        if (isnan(v)) {
            continue;
        }
        int x0 = CH_X + i * CH_W / hours + 1;
        int x1 = CH_X + (i + 1) * CH_W / hours - 2;
        int top = v > 0 ? ys(c, v) : CH_Y + CH_H;
        if (top > CH_Y + CH_H - 1) {
            top = CH_Y + CH_H - 1;
        }
        lv_color_t col = i == c->cur_h ? UI_COL_WHITE : ui_price_color(v);
        ui_d_rect(l, col, (c->cur_h >= 0 && i < c->cur_h) ? LV_OPA_40 : LV_OPA_COVER, x0, top, x1, CH_Y + CH_H - 1, 0);
    }
    const bool tomorrow = hours > c->today;
    if (tomorrow) {
        int x = CH_X + c->today * CH_W / hours;
        ui_d_rect(l, lv_color_hex(0x505050), LV_OPA_COVER, x - 1, CH_Y, x, CH_Y + CH_H + 26, 0);
    }

    /* thresholds */
    if (c->have_plug && c->is_auto) {
        for (int k = 0; k < 2; k++) {
            float v = k == 0 ? c->low : c->high;
            if (v < 0) {
                continue;
            }
            lv_color_t col = k == 0 ? UI_COL_PLUG : UI_COL_LGREY;
            int y = ys(c, v);
            ui_d_line(l, col, 2, CH_X, y, CH_X + CH_W, y, 10, 7);
            char f[16];
            ui_fmt_1(f, sizeof f, v);
            snprintf(b, sizeof b, k == 0 ? "ON \xE2\x89\xA4 %s" : "OFF \xE2\x89\xA5 %s", f);
            int tw = ui_text_width(UI_FONT_14, b);
            ui_d_rect(l, UI_COL_BG, LV_OPA_COVER, CH_X + CH_W - tw - 10, y - 20, CH_X + CH_W - 3, y - 3, 0);
            ui_d_text(l, UI_FONT_14, col, LV_TEXT_ALIGN_RIGHT, CH_X + CH_W - 6, y - 6, tw + 4, b);
        }
    }

    /* plan strip: runs of equal colour */
    const int sy = CH_Y + CH_H + 8, sh = 16, n = hours * 4;
    int run0 = 0, runc = -1;
    for (int j = 0; j <= n; j++) {
        int cc = -1;
        if (j < n) {
            cc = c->plan[j] == 1 ? 2 : (c->past[j] ? 0 : 1);
        }
        if (cc != runc) {
            if (runc >= 0) {
                int x0 = CH_X + run0 * CH_W / n, x1 = CH_X + j * CH_W / n - 1;
                lv_color_t col = runc == 2 ? UI_COL_PLUG : runc == 1 ? lv_color_hex(0x2A2A2A) : lv_color_hex(0x141414);
                ui_d_rect(l, col, LV_OPA_COVER, x0, sy, x1, sy + sh - 1, 0);
            }
            run0 = j;
            runc = cc;
        }
    }
    if (c->have_plug && !c->is_auto) {
        ui_d_text(l, UI_FONT_14, UI_COL_GREY, LV_TEXT_ALIGN_CENTER, CH_X + CH_W / 2, sy + 13, 300, "K\xC3\x84SIOHJAUS");
    } else if (c->have_plug && c->is_auto && !c->plan_known) {
        ui_d_text(l, UI_FONT_14, UI_COL_GREY, LV_TEXT_ALIGN_CENTER, CH_X + CH_W / 2, sy + 13, 400, "pistorasian tila ei tiedossa");
    }
    int nx = CH_X + (int)((int64_t)c->now_min * CH_W / (hours * 60));
    ui_d_rect(l, UI_COL_WHITE, LV_OPA_COVER, nx - 1, sy - 3, nx, sy + sh + 2, 0);

    /* hour labels (every third local hour, a repeated hour at DST end only once) and day names */
    for (int i = 0; i < hours; i++) {
        if (c->lab[i] % 3 != 0 || (i > 0 && c->lab[i] == c->lab[i - 1])) {
            continue;
        }
        snprintf(b, sizeof b, "%02d", c->lab[i]);
        ui_d_text(l, UI_FONT_14, UI_COL_LGREY, LV_TEXT_ALIGN_LEFT, CH_X + i * CH_W / hours + (i == c->today ? 6 : 2), sy + sh + 22, 30, b);
    }
    ui_d_text(l, UI_FONT_14, UI_COL_WHITE, LV_TEXT_ALIGN_LEFT, CH_X + 2, sy + sh + 44, 120, "t\xC3\xA4n\xC3\xA4\xC3\xA4n");
    if (tomorrow) {
        ui_d_text(l, UI_FONT_14, UI_COL_WHITE, LV_TEXT_ALIGN_LEFT, CH_X + c->today * CH_W / hours + 6, sy + sh + 44, 140, "huomenna");
    } else {
        ui_d_text(l, UI_FONT_14, UI_COL_GREY, LV_TEXT_ALIGN_RIGHT, CH_X + CH_W, sy + sh + 44, 300, "huomisen hinnat n. klo 14");
    }

    /* selected bar popup */
    if (c->sel >= 0 && c->sel < hours) {
        int i = c->sel;
        int bx = CH_X + i * CH_W / hours, bwid = CH_W / hours;
        ui_d_frame(l, UI_COL_YELLOW, 2, bx - 1, CH_Y - 2, bx + bwid, CH_Y + CH_H + 1, 0, false);
        const int pw = 250, ph = 74;
        int px = bx + bwid / 2 - pw / 2;
        if (px < CH_X) {
            px = CH_X;
        }
        if (px > CH_X + CH_W - pw) {
            px = CH_X + CH_W - pw;
        }
        ui_d_frame(l, UI_COL_WHITE, 2, px, CH_Y + 6, px + pw - 1, CH_Y + 6 + ph - 1, 8, true);
        snprintf(b, sizeof b, "%s %02d:00", i >= c->today ? "huom" : "klo", c->lab[i]);
        ui_d_text(l, UI_FONT_18, UI_COL_WHITE, LV_TEXT_ALIGN_LEFT, px + 12, CH_Y + 32, 150, b);
        if (!isnan(c->avg[i])) {
            char f[16];
            ui_fmt_price(f, sizeof f, c->avg[i]);
            snprintf(b, sizeof b, "%s c/kWh", f);
            ui_d_text(l, UI_FONT_22, ui_price_color(c->avg[i]), LV_TEXT_ALIGN_LEFT, px + 12, CH_Y + 58, 200, b);
        }
        int st = c->plan_known && c->is_auto && c->have_plug ? c->plan[i * 4 + 3] : -1;
        if (st >= 0) {
            ui_d_text(l, UI_FONT_16, st ? UI_COL_PLUG : UI_COL_GREY, LV_TEXT_ALIGN_RIGHT, px + pw - 12, CH_Y + 32, 90,
                      st ? "P\xC3\x84\xC3\x84LL\xC3\x84" : "POIS");
        }
    }
}

static void chart_click(lv_event_t *e)
{
    (void)e;
    lv_indev_t *in = lv_indev_active();
    if (!in || s_cd.hours == 0) {
        return;
    }
    lv_point_t p;
    lv_indev_get_point(in, &p);
    int sel = -1;
    if (p.x >= CH_X && p.x < CH_X + CH_W && p.y >= CH_Y - 10 && p.y < CH_Y + CH_H + 30) {
        sel = (p.x - CH_X) * s_cd.hours / CH_W;
        if (sel >= s_cd.hours) {
            sel = s_cd.hours - 1;
        }
    }
    s_cd.sel = sel;
    s_sig = 0;                          /* force the redraw check */
    lv_obj_invalidate(s_chart);
    if (sel >= 0) {
        lv_timer_reset(s_sel_tmr);
        lv_timer_resume(s_sel_tmr);
    } else {
        lv_timer_pause(s_sel_tmr);
    }
}

static void sel_expire(lv_timer_t *t)
{
    lv_timer_pause(t);
    s_cd.sel = -1;
    lv_obj_invalidate(s_chart);
}

static void plug_sel_cb(lv_event_t *e)
{
    int n = ui_snap()->cfg.plug_count;
    if (n < 2) {
        return;
    }
    int i = ui_sel_plug() + ui_sel_event_dir(&s_selw, e);
    ui_set_sel_plug((i + n) % n);
    ui_prices_update(ui_snap(), true);
}

/* ---- Build / update -------------------------------------------------------------------------- */
void ui_prices_build(lv_obj_t *parent)
{
    l_val = ui_text(parent, UI_FONT_NUM, UI_COL_GREY, LV_TEXT_ALIGN_LEFT, 0, 160, 0, "");
    l_unit = ui_text(parent, UI_FONT_30, UI_COL_WHITE, LV_TEXT_ALIGN_LEFT, 0, 150, 0, "c/kWh");
    l_when = ui_text(parent, UI_FONT_22, UI_COL_LGREY, LV_TEXT_ALIGN_CENTER, 512, 196, 500, "");
    ui_sel_create(&s_selw, parent, 24, 76, plug_sel_cb, NULL);
    l_plug = ui_text(parent, UI_FONT_18, UI_COL_LGREY, LV_TEXT_ALIGN_LEFT, 24, 160, 250, "");

    s_chart = ui_obj(parent);
    lv_obj_set_pos(s_chart, 0, OBJ_Y);
    lv_obj_set_size(s_chart, UI_W, 540 - OBJ_Y);
    lv_obj_add_flag(s_chart, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_chart, chart_draw, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(s_chart, chart_click, LV_EVENT_CLICKED, NULL);
    s_cd.sel = -1;
    s_sel_tmr = lv_timer_create(sel_expire, SEL_MS, NULL);
    lv_timer_pause(s_sel_tmr);
}

static void price_block(const app_snapshot_t *s)
{
    float v = 0;
    int idx = s->time_valid ? pr_index_at(&s->prices, s->now) : -1;
    bool have = idx >= 0;
    char val[16], when[40];
    lv_color_t col = UI_COL_GREY;
    if (have) {
        v = s->prices.s[idx].price;
        ui_fmt_price(val, sizeof val, v);
        col = ui_price_color(v);
        char a[8], b[8];
        ps_utc_t st = s->prices.s[idx].start;
        ui_fmt_hhmm(a, sizeof a, st);
        ui_fmt_hhmm(b, sizeof b, st + PS_SLOT_SEC);
        snprintf(when, sizeof when, "klo %s\xE2\x80\x93%s", a, b);
    } else {
        snprintf(val, sizeof val, "--,--");
        snprintf(when, sizeof when, "hintaa ei saatavilla");
    }
    ui_set_color(l_val, col);
    if (strcmp(val, s_val) != 0) {
        snprintf(s_val, sizeof s_val, "%s", val);
        lv_label_set_text(l_val, val);
        int w = ui_text_width(UI_FONT_NUM, val), uw = ui_text_width(UI_FONT_30, "c/kWh");
        int x0 = 512 - (w + 14 + uw) / 2;
        lv_obj_set_x(l_val, x0);
        lv_obj_set_x(l_unit, x0 + w + 14);
    }
    ui_set_text(l_when, when);
}

static void chart_data(const app_snapshot_t *s, chart_t *c)
{
    int keep_sel = c->sel;
    memset(c, 0, sizeof *c);
    c->sel = keep_sel;
    c->cur_h = -1;
    if (!s->time_valid) {
        return;
    }
    const ps_utc_t now = s->now;
    const ps_utc_t m0 = ui_local_midnight(now, 0), m1 = ui_local_midnight(now, 1), m2 = ui_local_midnight(now, 2);
    int n0 = (int)((m1 - m0) / 3600), n1 = (int)((m2 - m1) / 3600);   /* 23, 24 or 25 */
    if (n0 < 1 || n0 > MAX_COLS / 2 || n1 < 1 || n1 > MAX_COLS / 2) {
        return;   /* not a plausible local day: draw nothing rather than garbage */
    }
    c->today = n0;
    pr_hourly(&s->prices, m0, n0 + n1, c->avg);   /* m1 == m0 + n0 h: one run of real hours */
    bool tomorrow = false;
    for (int i = n0; i < n0 + n1; i++) {
        if (!isnan(c->avg[i])) {
            tomorrow = true;
        }
    }
    c->hours = tomorrow ? n0 + n1 : n0;
    for (int i = 0; i < c->hours; i++) {
        struct tm lt;
        ui_local_tm(m0 + (ps_utc_t)i * 3600, &lt);
        c->lab[i] = (uint8_t)lt.tm_hour;
    }
    c->cur_h = (int)((now - m0) / 3600);
    if (c->cur_h > n0 - 1) {
        c->cur_h = n0 - 1;
    }
    c->now_min = (int)((now - m0) / 60);
    float mx = 20;
    for (int i = 0; i < c->hours; i++) {
        if (!isnan(c->avg[i]) && c->avg[i] > mx) {
            mx = c->avg[i];
        }
    }

    int p = ui_sel_plug();
    ui_plug_state_t ps = ui_plug_state(s, p);
    c->have_plug = ps != UI_PS_NONE;
    for (int j = 0; j < c->hours * 4; j++) {
        c->plan[j] = -1;
        ps_utc_t st = m0 + (ps_utc_t)PS_SLOT_SEC * j;
        c->past[j] = st + PS_SLOT_SEC <= now;
    }
    if (c->have_plug) {
        const set_plug_t *cp = &s->cfg.plug[p];
        c->is_auto = cp->mode == CTL_MODE_AUTO;
        c->low = cp->thr.on_below;
        c->high = cp->thr.off_above;
        c->plan_known = ps == UI_PS_ON || ps == UI_PS_OFF;
        if (c->is_auto && c->high > mx) {
            mx = c->high;
        }
        if (c->is_auto && c->plan_known) {
            int8_t *pl = ui_plan_buf();
            ctl_plan(cp->mode, &cp->thr, &s->plug[p].ctl, ps == UI_PS_ON, &s->prices, now, pl);
            for (int j = 0; j < c->hours * 4; j++) {
                ps_utc_t st = m0 + (ps_utc_t)PS_SLOT_SEC * j;
                int idx = pr_index_at(&s->prices, st);
                if (idx >= 0) {
                    c->plan[j] = pl[idx];
                }
            }
        }
    }
    c->maxp = mx * 1.08f;
}

void ui_prices_update(const app_snapshot_t *s, bool force)
{
    price_block(s);
    ui_sel_update(&s_selw, s);
    if (s->cfg.plug_count >= 2) {
        ui_set_text(l_plug, s->cfg.plug[ui_sel_plug()].name);
        lv_obj_remove_flag(l_plug, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(l_plug, LV_OBJ_FLAG_HIDDEN);
    }

    chart_data(s, &s_cd);
    uint32_t sig = ui_hash(0, &s_cd, sizeof s_cd);
    if (force || sig != s_sig) {
        s_sig = sig;
        lv_obj_invalidate(s_chart);
    }
}
