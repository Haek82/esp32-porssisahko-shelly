/**
 * @file ctl.c
 * @brief Price-threshold plug control (pure C, T4). See ctl.h and README.md.
 *
 * Port of shelly_poc/control.js (decide, tick, buildPlan) and the approved UI simulation in
 * docs/ui-mockup.html (decide, plan, nextSwitch). Only reads pr_store_t fields directly
 * (st->s[], st->n); no pr_* calls, so this file builds and tests on its own.
 *
 * Safety rules on top of the prototype (they never make the plug switch where the prototype
 * would not, they only suppress switching on bad input):
 *  - A price that is NaN or infinite is KEEP (never switches).
 *  - Invalid thresholds (see ctl_thr_valid) give KEEP for every price.
 */
#include "ctl.h"

#include <math.h>
#include <stddef.h>

/* ---- helpers ------------------------------------------------------------------------------ */

/** Number of usable slots in the store (defensive against a corrupt n). */
static int store_n(const pr_store_t *st)
{
    if (st == NULL || st->n <= 0) {
        return 0;
    }
    return st->n > PR_MAX_SLOTS ? PR_MAX_SLOTS : st->n;
}

static ps_utc_t slot_end(const pr_slot_t *sl)
{
    return sl->start + PS_SLOT_SEC;
}

/** Index of the slot with start <= now < start + PS_SLOT_SEC, or -1. */
static int slot_index_at(const pr_store_t *st, ps_utc_t now)
{
    int n = store_n(st);
    for (int i = 0; i < n; i++) {
        if (st->s[i].start <= now && now < slot_end(&st->s[i])) {
            return i;
        }
    }
    return -1;
}

/* ---- thresholds and decision -------------------------------------------------------------- */

void ctl_state_init(ctl_state_t *s)
{
    if (s == NULL) {
        return;
    }
    s->last_applied = -1;
    s->override = false;
}

static bool thr_in_range(float v)
{
    return isfinite(v) && v >= CTL_THR_MIN && v <= CTL_THR_MAX;
}

bool ctl_thr_valid(const ctl_thr_t *t)
{
    if (t == NULL) {
        return false;
    }
    if (!thr_in_range(t->on_below) || !thr_in_range(t->off_above)) {
        return false;
    }
    return t->on_below <= t->off_above;
}

ctl_decision_t ctl_decide(float price, const ctl_thr_t *t)
{
    if (!isfinite(price) || !ctl_thr_valid(t)) {
        return CTL_KEEP;
    }
    /* ON is checked first (as the prototype): with equal thresholds, price == threshold -> ON. */
    if (price <= t->on_below) {
        return CTL_ON;
    }
    if (price >= t->off_above) {
        return CTL_OFF;
    }
    return CTL_KEEP;
}

/* ---- controller tick ---------------------------------------------------------------------- */

ctl_cmd_t ctl_evaluate(ctl_mode_t mode, const ctl_thr_t *t, ctl_state_t *s,
                       bool have_price, float price, bool plug_known, bool plug_on)
{
    ctl_cmd_t cmd = { .send = false, .on = false };

    if (s == NULL || t == NULL || mode != CTL_MODE_AUTO || !have_price) {
        return cmd;
    }
    ctl_decision_t d = ctl_decide(price, t);
    if (d == CTL_KEEP || (int)d == (int)s->last_applied) {
        return cmd; /* no edge: a manual override holds */
    }
    if (!plug_known) {
        return cmd; /* last_applied unchanged: the next tick retries */
    }
    bool want = (d == CTL_ON);
    if (plug_on == want) {
        /* already in the wanted state: take it as applied, no command */
        s->last_applied = (int8_t)d;
        s->override = false;
        return cmd;
    }
    cmd.send = true;
    cmd.on = want;
    return cmd;
}

void ctl_command_done(ctl_state_t *s, bool on)
{
    if (s == NULL) {
        return;
    }
    s->last_applied = on ? 1 : 0;
    s->override = false;
}

void ctl_manual_switch(ctl_mode_t mode, ctl_state_t *s)
{
    if (s == NULL) {
        return;
    }
    if (mode == CTL_MODE_AUTO) {
        s->override = true;
    }
}

void ctl_settings_changed(ctl_state_t *s)
{
    ctl_state_init(s);
}

/* ---- plan, next switch, summary ----------------------------------------------------------- */

void ctl_plan(ctl_mode_t mode, const ctl_thr_t *t, const ctl_state_t *s, bool plug_on,
              const pr_store_t *st, ps_utc_t now, int8_t *out)
{
    int n = store_n(st);
    if (out == NULL) {
        return;
    }
    for (int i = 0; i < n; i++) {
        out[i] = -1;
    }
    if (mode != CTL_MODE_AUTO || t == NULL) {
        return;
    }

    /* Simulate the controller with an ideal plug (every command succeeds). */
    int8_t state = plug_on ? 1 : 0;
    int8_t applied = (s != NULL) ? s->last_applied : -1;
    for (int i = 0; i < n; i++) {
        if (slot_end(&st->s[i]) <= now) {
            continue; /* ended before now: -1 */
        }
        ctl_decision_t d = ctl_decide(st->s[i].price, t);
        if (d != CTL_KEEP && (int)d != (int)applied) {
            state = (int8_t)d;
            applied = (int8_t)d;
        }
        out[i] = state;
    }
}

ctl_next_t ctl_next_switch(const pr_store_t *st, const int8_t *plan, ps_utc_t now)
{
    ctl_next_t r = { .found = false, .at = 0, .on = false, .price = NAN };
    int n = store_n(st);
    if (plan == NULL) {
        return r;
    }
    int cur = slot_index_at(st, now);
    if (cur < 0 || plan[cur] < 0) {
        return r; /* no price now (unknown current state) or MANUAL */
    }
    for (int i = cur + 1; i < n; i++) {
        if (plan[i] >= 0 && plan[i] != plan[cur]) {
            r.found = true;
            r.at = st->s[i].start;
            r.on = plan[i] == 1;
            r.price = st->s[i].price;
            return r;
        }
    }
    return r;
}

ctl_summary_t ctl_summarize(const pr_store_t *st, const int8_t *plan, ps_utc_t now, int window_sec)
{
    ctl_summary_t r = { .on_hours = 0.0f, .avg_on_price = NAN, .truncated = true };
    int n = store_n(st);
    if (window_sec < 0) {
        window_sec = 0;
    }
    ps_utc_t wend = now + (ps_utc_t)window_sec;
    if (n > 0) {
        r.truncated = slot_end(&st->s[n - 1]) < wend;
    }
    if (plan == NULL) {
        return r;
    }

    int64_t on_sec = 0;
    double sum = 0.0;
    int cnt = 0;
    for (int i = 0; i < n; i++) {
        if (plan[i] != 1) {
            continue;
        }
        ps_utc_t a = st->s[i].start > now ? st->s[i].start : now;
        ps_utc_t b = slot_end(&st->s[i]) < wend ? slot_end(&st->s[i]) : wend;
        if (b <= a) {
            continue; /* outside the window */
        }
        on_sec += (int64_t)(b - a);
        if (isfinite(st->s[i].price)) {
            sum += st->s[i].price;
            cnt++;
        }
    }
    r.on_hours = (float)((double)on_sec / 3600.0);
    if (cnt > 0) {
        r.avg_on_price = (float)(sum / cnt);
    }
    return r;
}
