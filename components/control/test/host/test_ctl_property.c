/* Host tests: randomized properties.
 *  1. Simulating ctl_evaluate tick by tick with an ideal plug gives exactly the state sequence of
 *     ctl_plan (random prices incl. NaN and gaps, random thresholds incl. equal and invalid ones,
 *     random start state, random "now", random manual switches with a re-plan).
 *  2. ctl_next_switch and ctl_summarize agree with that simulated sequence (brute force).
 *  3. With failing commands: never a command that matches the plug, never in MANUAL, never on a
 *     NaN price or in the KEEP band, and after every successful tick the plug matches a re-plan.
 * Deterministic seed; a failing trial prints its number and seed. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ctl.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

#define BASE_UTC ((ps_utc_t)1795557600) /* 2026-11-24T22:00:00Z */
#define TRIALS   4000

static uint32_t g_rng;

static uint32_t rnd(void)
{
    /* xorshift32 */
    uint32_t x = g_rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g_rng = x;
    return x;
}

static int rnd_int(int lo, int hi) /* inclusive */
{
    return lo + (int)(rnd() % (uint32_t)(hi - lo + 1));
}

static bool chance(int percent)
{
    return rnd_int(0, 99) < percent;
}

typedef struct {
    pr_store_t  st;
    ctl_thr_t   thr;
    ctl_mode_t  mode;
    ctl_state_t s;
    bool        plug;
    ps_utc_t    now0;
} trial_t;

static trial_t g_t;
static int8_t  g_plan[PR_MAX_SLOTS];
static int8_t  g_sim[PR_MAX_SLOTS]; /* simulated plug state per slot (-1: slot not reached) */
static char    g_msg[128];

static void make_trial(trial_t *t)
{
    memset(t, 0, sizeof *t);
    int n = chance(10) ? rnd_int(1, 8) : rnd_int(1, PR_MAX_SLOTS);
    ps_utc_t start = BASE_UTC - (ps_utc_t)rnd_int(0, 96) * PS_SLOT_SEC;
    for (int i = 0; i < n; i++) {
        if (i > 0) {
            start += PS_SLOT_SEC;
            if (chance(4)) {
                start += (ps_utc_t)rnd_int(1, 8) * PS_SLOT_SEC; /* gap in the data */
            }
        }
        t->st.s[i].start = start;
        t->st.s[i].price = chance(3) ? NAN : (float)rnd_int(-10, 60) * 0.5f; /* -5 .. 30 */
    }
    t->st.n = n;

    float on = (float)rnd_int(-4, 40) * 0.5f;
    float off = chance(12) ? on : on + (float)rnd_int(1, 20) * 0.5f;
    if (chance(4)) { /* invalid: swapped */
        float tmp = on;
        on = off + 0.5f;
        off = tmp;
    }
    t->thr.on_below = on;
    t->thr.off_above = off;
    t->mode = chance(10) ? CTL_MODE_MANUAL : CTL_MODE_AUTO;
    t->s.last_applied = (int8_t)rnd_int(-1, 1);
    t->s.override = chance(20);
    t->plug = chance(50);

    ps_utc_t first = t->st.s[0].start;
    ps_utc_t last_end = t->st.s[n - 1].start + PS_SLOT_SEC;
    int span_min = (int)((last_end - first) / 60) + 60;
    t->now0 = first - 30 * 60 + (ps_utc_t)rnd_int(0, span_min) * 60; /* minute aligned */
    if (chance(30)) {
        t->now0 += rnd_int(1, 59); /* odd seconds (summary brute force is skipped then) */
    }
}

/** Index of the slot containing t, or -1. */
static int slot_at(const pr_store_t *st, ps_utc_t t)
{
    for (int i = 0; i < st->n; i++) {
        if (st->s[i].start <= t && t < st->s[i].start + PS_SLOT_SEC) {
            return i;
        }
    }
    return -1;
}

/* ---- property 1 + 2 ----------------------------------------------------------------------- */

/**
 * Runs one trial. fail_pct: probability of a failed command (0 = ideal plug).
 * manual_pct: probability of a manual switch before a tick.
 * Returns true when no manual switch and no failure happened (then g_sim is comparable to the
 * plan made at now0).
 */
static bool run_trial(int trial, int fail_pct, int manual_pct)
{
    trial_t *t = &g_t;
    int n = t->st.n;
    bool clean = true;
    bool need_replan = false;

    ctl_plan(t->mode, &t->thr, &t->s, t->plug, &t->st, t->now0, g_plan);
    for (int i = 0; i < n; i++) {
        g_sim[i] = -1;
    }

    for (int i = 0; i < n; i++) {
        ps_utc_t start = t->st.s[i].start;
        ps_utc_t end = start + PS_SLOT_SEC;
        if (end <= t->now0) {
            snprintf(g_msg, sizeof g_msg, "trial %d: past slot %d", trial, i);
            TEST_ASSERT_EQUAL_INT_MESSAGE(-1, g_plan[i], g_msg);
            continue;
        }
        /* ticks: first at max(start, now0) (the controller runs every 15 s), then a few more */
        ps_utc_t tk = start > t->now0 ? start : t->now0;
        int extra = rnd_int(0, 3);
        for (int k = 0; k <= extra; k++) {
            if (k > 0) {
                ps_utc_t room = end - 1 - tk;
                if (room <= 0) {
                    break;
                }
                tk += 1 + (ps_utc_t)(rnd() % (uint32_t)room);
            }
            if (need_replan) {
                /* the previous command failed: re-plan from the real state at this tick */
                ctl_plan(t->mode, &t->thr, &t->s, t->plug, &t->st, tk, g_plan);
                need_replan = false;
            }
            if (manual_pct > 0 && chance(manual_pct)) {
                t->plug = !t->plug;
                ctl_manual_switch(t->mode, &t->s);
                if (t->mode == CTL_MODE_AUTO) {
                    TEST_ASSERT_TRUE(t->s.override);
                }
                ctl_plan(t->mode, &t->thr, &t->s, t->plug, &t->st, tk, g_plan);
                clean = false;
            }
            float price = t->st.s[i].price;
            bool before = t->plug;
            int8_t la_before = t->s.last_applied;
            ctl_cmd_t c = ctl_evaluate(t->mode, &t->thr, &t->s, true, price, true, t->plug);
            ctl_decision_t d = ctl_decide(price, &t->thr);

            snprintf(g_msg, sizeof g_msg, "trial %d slot %d tick %d price %.2f thr %.1f/%.1f",
                     trial, i, k, (double)price, (double)t->thr.on_below, (double)t->thr.off_above);
            /* invariants of every tick */
            if (c.send) {
                TEST_ASSERT_TRUE_MESSAGE(t->mode == CTL_MODE_AUTO, g_msg);
                TEST_ASSERT_TRUE_MESSAGE(isfinite(price), g_msg);
                TEST_ASSERT_TRUE_MESSAGE(d != CTL_KEEP, g_msg);
                TEST_ASSERT_TRUE_MESSAGE(c.on == (d == CTL_ON), g_msg);
                TEST_ASSERT_TRUE_MESSAGE(c.on != before, g_msg);
                TEST_ASSERT_TRUE_MESSAGE((int)d != (int)la_before, g_msg);
            }
            bool failed = false;
            if (c.send) {
                if (fail_pct > 0 && chance(fail_pct)) {
                    failed = true; /* no ctl_command_done, plug unchanged */
                    clean = false;
                } else {
                    t->plug = c.on;
                    ctl_command_done(&t->s, c.on);
                }
            }
            if (failed) {
                /* The next tick retries if the price is still decisive. The plan made now assumed
                   success, so it is re-made from the real state at the next tick. */
                need_replan = true;
                continue;
            }
            if (t->mode == CTL_MODE_AUTO) {
                TEST_ASSERT_EQUAL_INT_MESSAGE(g_plan[i], t->plug ? 1 : 0, g_msg);
            } else {
                TEST_ASSERT_EQUAL_INT_MESSAGE(-1, g_plan[i], g_msg);
                TEST_ASSERT_EQUAL_MESSAGE(before, t->plug, g_msg);
            }
        }
        g_sim[i] = t->plug ? 1 : 0;
    }
    return clean;
}

static void check_next_and_summary(int trial)
{
    const trial_t *t = &g_t;
    int n = t->st.n;
    /* recompute the plan at now0 from the initial trial state is not needed: run_trial was clean,
       so g_plan is still the plan made at now0 */
    ctl_next_t nx = ctl_next_switch(&t->st, g_plan, t->now0);
    int cur = slot_at(&t->st, t->now0);
    bool want_found = false;
    int want_i = -1;
    if (cur >= 0 && t->mode == CTL_MODE_AUTO) {
        for (int i = cur + 1; i < n; i++) {
            if (g_sim[i] != g_sim[cur]) {
                want_found = true;
                want_i = i;
                break;
            }
        }
    }
    snprintf(g_msg, sizeof g_msg, "trial %d next switch (cur %d, want %d)", trial, cur, want_i);
    TEST_ASSERT_EQUAL_MESSAGE(want_found, nx.found, g_msg);
    if (want_found) {
        TEST_ASSERT_TRUE_MESSAGE(nx.at == t->st.s[want_i].start, g_msg);
        TEST_ASSERT_EQUAL_MESSAGE(g_sim[want_i] == 1, nx.on, g_msg);
        if (isnan(t->st.s[want_i].price)) {
            TEST_ASSERT_TRUE_MESSAGE(isnan(nx.price), g_msg);
        } else {
            TEST_ASSERT_EQUAL_FLOAT_MESSAGE(t->st.s[want_i].price, nx.price, g_msg);
        }
    }

    if (t->now0 % 60 != 0) {
        return;
    }
    static const int windows[] = { 3600, 6 * 3600, 24 * 3600, 48 * 3600 };
    int w = windows[rnd_int(0, 3)];
    ctl_summary_t sm = ctl_summarize(&t->st, g_plan, t->now0, w);

    /* brute force: walk the window minute by minute (slot edges are minute aligned) */
    long on_min = 0;
    double sum = 0;
    int cnt = 0;
    int last_counted = -1;
    int cursor = 0;
    for (ps_utc_t m = t->now0; m < t->now0 + w; m += 60) {
        while (cursor < n && t->st.s[cursor].start + PS_SLOT_SEC <= m) {
            cursor++;
        }
        int i = (cursor < n && t->st.s[cursor].start <= m) ? cursor : -1;
        if (i < 0 || g_sim[i] != 1 || t->mode != CTL_MODE_AUTO) { /* MANUAL plans nothing */
            continue;
        }
        on_min++;
        if (i != last_counted) {
            last_counted = i;
            if (isfinite(t->st.s[i].price)) {
                sum += t->st.s[i].price;
                cnt++;
            }
        }
    }
    snprintf(g_msg, sizeof g_msg, "trial %d summary window %d", trial, w);
    TEST_ASSERT_FLOAT_WITHIN_MESSAGE(1e-4f, (float)on_min / 60.0f, sm.on_hours, g_msg);
    if (cnt == 0) {
        TEST_ASSERT_TRUE_MESSAGE(isnan(sm.avg_on_price), g_msg);
    } else {
        TEST_ASSERT_FLOAT_WITHIN_MESSAGE(1e-3f, (float)(sum / cnt), sm.avg_on_price, g_msg);
    }
    ps_utc_t last_end = t->st.s[n - 1].start + PS_SLOT_SEC;
    TEST_ASSERT_EQUAL_MESSAGE(last_end < t->now0 + w, sm.truncated, g_msg);
}

static void test_property_ideal_plug_matches_plan(void)
{
    g_rng = 0x2545F491u;
    int clean = 0;
    for (int trial = 0; trial < TRIALS; trial++) {
        make_trial(&g_t);
        if (run_trial(trial, 0, 0)) {
            clean++;
            check_next_and_summary(trial);
        }
    }
    TEST_ASSERT_EQUAL_INT(TRIALS, clean);
}

static void test_property_manual_switch_and_replan(void)
{
    g_rng = 0x9E3779B9u;
    for (int trial = 0; trial < TRIALS; trial++) {
        make_trial(&g_t);
        run_trial(trial, 0, 3);
    }
}

static void test_property_failing_commands(void)
{
    g_rng = 0x12345678u;
    for (int trial = 0; trial < TRIALS; trial++) {
        make_trial(&g_t);
        run_trial(trial, 35, 2);
    }
}

/* A dense trial on the boundary: prices only at the two thresholds and in between. */
static void test_property_threshold_values_only(void)
{
    g_rng = 0xCAFEBABEu;
    for (int trial = 0; trial < TRIALS; trial++) {
        make_trial(&g_t);
        for (int i = 0; i < g_t.st.n; i++) {
            int r = rnd_int(0, 2);
            float mid = (g_t.thr.on_below + g_t.thr.off_above) / 2.0f;
            g_t.st.s[i].price = r == 0 ? g_t.thr.on_below : r == 1 ? g_t.thr.off_above : mid;
        }
        if (run_trial(trial, 0, 0)) {
            check_next_and_summary(trial);
        }
    }
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_property_ideal_plug_matches_plan);
    RUN_TEST(test_property_manual_switch_and_replan);
    RUN_TEST(test_property_failing_commands);
    RUN_TEST(test_property_threshold_values_only);
    return UNITY_END();
}
