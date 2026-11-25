/* Host tests: ctl_plan, ctl_next_switch, ctl_summarize. Main scenario: the real Nord Pool FI
 * prices embedded in docs/ui-mockup.html (array P, 192 quarter-hours, 25.11.2026 00:00 Finnish
 * time = 2026-11-24T22:00:00Z) with thresholds 10 / 20 c, as the owner approved visually. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ctl.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

/* docs/ui-mockup.html, const P (c/kWh incl. VAT), slot 0 = 25.11 00:00 Finnish time */
static const float MOCKUP_P[192] = {
    14.26f, 14.26f, 14.26f, 14.26f, 14.26f, 18.83f, 18.48f, 17.3f, 18.83f, 17.32f, 14.85f, 13.7f,
    17.76f, 15.14f, 15.14f, 14.07f, 17.49f, 17.57f, 15.14f, 15.06f, 15.74f, 15.22f, 15.26f, 18.14f,
    15.26f, 15.76f, 16.05f, 18.75f, 24.02f, 21.71f, 18.82f, 18.33f, 24.16f, 25.03f, 22.73f, 22.74f,
    24.56f, 24.3f, 25.02f, 23.32f, 21.42f, 21.2f, 21.2f, 18.83f, 18.83f, 18.83f, 22.74f, 20.06f,
    23.14f, 23.1f, 19.59f, 18.82f, 23.53f, 23.02f, 20.21f, 18.82f, 20.27f, 18.83f, 18.82f, 18.82f,
    22.67f, 19.5f, 18.83f, 18.82f, 22.03f, 21.03f, 23.49f, 21.63f, 17.9f, 17.82f, 18.4f, 18.59f,
    15.67f, 16.23f, 16.69f, 17.44f, 15.53f, 14.63f, 12.57f, 11.98f, 12.18f, 10.75f, 10.04f, 9.02f,
    13.39f, 11.88f, 10.44f, 10.11f, 10.98f, 11.48f, 10.87f, 9.63f, 11.62f, 11.29f, 9.5f, 8.67f,
    9.31f, 9.33f, 9.19f, 8.51f, 11.43f, 18.59f, 22.64f, 22.64f, 18.23f, 18.83f, 19.68f, 21.07f,
    18.23f, 18.83f, 20.08f, 20.67f, 18.82f, 18.82f, 18.82f, 20.08f, 15.05f, 18.17f, 21.07f, 24.0f,
    20.39f, 24.67f, 26.24f, 26.72f, 24.66f, 25.47f, 28.8f, 30.86f, 34.77f, 37.65f, 39.65f, 43.79f,
    40.16f, 43.07f, 43.46f, 42.4f, 42.72f, 42.81f, 43.16f, 41.27f, 42.93f, 41.39f, 41.29f, 40.31f,
    42.03f, 40.52f, 40.51f, 40.57f, 40.58f, 40.16f, 40.07f, 43.98f, 40.91f, 41.63f, 43.5f, 43.4f,
    41.04f, 42.54f, 43.21f, 43.96f, 39.44f, 41.31f, 43.48f, 44.19f, 38.71f, 42.91f, 43.17f, 43.93f,
    43.17f, 42.22f, 39.64f, 38.22f, 43.17f, 40.01f, 40.36f, 39.65f, 40.43f, 36.78f, 36.72f, 35.06f,
    34.21f, 32.13f, 28.91f, 25.93f, 34.75f, 33.22f, 31.12f, 27.84f, 31.38f, 29.09f, 27.17f, 23.48f
};

#define BASE_UTC ((ps_utc_t)1795557600) /* 2026-11-24T22:00:00Z = 25.11.2026 00:00 EET */
#define SLOT(i)  (BASE_UTC + (ps_utc_t)(i) * PS_SLOT_SEC)
#define MINS(m)  ((ps_utc_t)(m) * 60)

static const ctl_thr_t THR = { 10.0f, 20.0f };

static pr_store_t g_st;
static int8_t     g_plan[PR_MAX_SLOTS];

static void load_mockup(int n)
{
    memset(&g_st, 0, sizeof g_st);
    for (int i = 0; i < n; i++) {
        g_st.s[i].start = SLOT(i);
        g_st.s[i].price = MOCKUP_P[i];
    }
    g_st.n = n;
}

/* Runs the controller from slot 0 with one tick per slot start and a working plug that starts
 * OFF (as the mockup's autoAt). Ticks slots [0, upto). Returns the number of commands sent. */
static int run_history(int upto, ctl_state_t *s, bool *plug)
{
    int sends = 0;
    ctl_state_init(s);
    *plug = false;
    for (int i = 0; i < upto; i++) {
        ctl_cmd_t c = ctl_evaluate(CTL_MODE_AUTO, &THR, s, true, g_st.s[i].price, true, *plug);
        if (c.send) {
            sends++;
            *plug = c.on;
            ctl_command_done(s, c.on);
        }
    }
    return sends;
}

static void assert_plan_range(int from, int to, int8_t want)
{
    for (int i = from; i < to; i++) {
        char msg[32];
        snprintf(msg, sizeof msg, "slot %d", i);
        TEST_ASSERT_EQUAL_INT_MESSAGE(want, g_plan[i], msg);
    }
}

/* ---- the approved mockup scenario --------------------------------------------------------- */

/* Facts verified from the data (not taken on trust):
 *  - slots 0..27 are 13.70..18.83 (KEEP); slot 28 = 24.02 is the first decisive price (OFF), so
 *    the plug that started OFF stays OFF and no command is sent.
 *  - slots 78..82 (19:30..20:30) = 12.57 11.98 12.18 10.75 10.04: KEEP, still OFF.
 *  - slot 83 (20:45) = 9.02 <= 10: ON. Slots 84..101 stay below 20 (max 18.59 at 26.11 01:15).
 *  - slot 102 (26.11 01:30) = 22.64 >= 20: OFF. No price <= 10 after that (min 15.05), so OFF to
 *    the end of the data (26.11 23:45). */
static void test_mockup_2045_plug_on_next_off_0130(void)
{
    load_mockup(192);
    ctl_state_t s;
    bool plug;
    TEST_ASSERT_EQUAL_INT(0, run_history(83, &s, &plug)); /* nothing sent before 20:45 */
    TEST_ASSERT_FALSE(plug);
    TEST_ASSERT_EQUAL_INT(0, s.last_applied);              /* OFF adopted at slot 28 */

    ps_utc_t now = SLOT(83); /* 25.11 20:45 Finnish time */

    /* plan before the 20:45 tick ran: the current slot already shows the coming ON */
    ctl_plan(CTL_MODE_AUTO, &THR, &s, plug, &g_st, now, g_plan);
    assert_plan_range(0, 83, -1);
    assert_plan_range(83, 102, 1);
    assert_plan_range(102, 192, 0);

    /* the 20:45 tick switches ON */
    ctl_cmd_t c = ctl_evaluate(CTL_MODE_AUTO, &THR, &s, true, g_st.s[83].price, true, plug);
    TEST_ASSERT_TRUE(c.send);
    TEST_ASSERT_TRUE(c.on);
    plug = true;
    ctl_command_done(&s, true);

    /* plan after it: identical */
    ctl_plan(CTL_MODE_AUTO, &THR, &s, plug, &g_st, now, g_plan);
    assert_plan_range(0, 83, -1);
    assert_plan_range(83, 102, 1);
    assert_plan_range(102, 192, 0);

    ctl_next_t nx = ctl_next_switch(&g_st, g_plan, now);
    TEST_ASSERT_TRUE(nx.found);
    TEST_ASSERT_FALSE(nx.on);
    TEST_ASSERT_TRUE(nx.at == SLOT(102));
    TEST_ASSERT_EQUAL_INT(MINS(24 * 60 + 90), (int)(nx.at - BASE_UTC)); /* 26.11 01:30 EET */
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 22.64f, nx.price);

    /* next 24 h: ON 20:45..01:30 = 19 slots = 4.75 h, mean of P[83..101] */
    ctl_summary_t sm = ctl_summarize(&g_st, g_plan, now, 24 * 3600);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 4.75f, sm.on_hours);
    double sum = 0;
    for (int i = 83; i <= 101; i++) {
        sum += MOCKUP_P[i];
    }
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, (float)(sum / 19.0), sm.avg_on_price);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 10.802f, sm.avg_on_price);
    TEST_ASSERT_FALSE(sm.truncated);
}

static void test_mockup_2044_next_on_2045(void)
{
    load_mockup(192);
    ctl_state_t s;
    bool plug;
    run_history(83, &s, &plug);
    ps_utc_t now = SLOT(82) + MINS(14); /* 20:44 */
    ctl_plan(CTL_MODE_AUTO, &THR, &s, plug, &g_st, now, g_plan);
    assert_plan_range(0, 82, -1);
    TEST_ASSERT_EQUAL_INT(0, g_plan[82]);
    ctl_next_t nx = ctl_next_switch(&g_st, g_plan, now);
    TEST_ASSERT_TRUE(nx.found);
    TEST_ASSERT_TRUE(nx.on);
    TEST_ASSERT_TRUE(nx.at == SLOT(83));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 9.02f, nx.price);
    /* 24 h from 20:44 ends at 26.11 20:44: ON slots 83..101 fully inside */
    ctl_summary_t sm = ctl_summarize(&g_st, g_plan, now, 24 * 3600);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 4.75f, sm.on_hours);
    TEST_ASSERT_FALSE(sm.truncated);
}

static void test_mockup_2050_partial_current_slot(void)
{
    load_mockup(192);
    ctl_state_t s;
    bool plug;
    run_history(84, &s, &plug); /* includes the 20:45 tick */
    TEST_ASSERT_TRUE(plug);
    ps_utc_t now = SLOT(83) + MINS(5); /* 20:50 */
    ctl_plan(CTL_MODE_AUTO, &THR, &s, plug, &g_st, now, g_plan);
    TEST_ASSERT_EQUAL_INT(1, g_plan[83]);
    ctl_summary_t sm = ctl_summarize(&g_st, g_plan, now, 24 * 3600);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 4.75f - 5.0f / 60.0f, sm.on_hours); /* 20:50..01:30 */
    ctl_next_t nx = ctl_next_switch(&g_st, g_plan, now);
    TEST_ASSERT_TRUE(nx.found);
    TEST_ASSERT_TRUE(nx.at == SLOT(102));
}

static void test_mockup_today_only(void)
{
    load_mockup(96); /* tomorrow's prices not out yet */
    ctl_state_t s;
    bool plug;
    run_history(84, &s, &plug);
    ps_utc_t now = SLOT(83);
    ctl_plan(CTL_MODE_AUTO, &THR, &s, plug, &g_st, now, g_plan);
    assert_plan_range(0, 83, -1);
    assert_plan_range(83, 96, 1); /* 9.02 .. 8.67, all below 20 */
    ctl_next_t nx = ctl_next_switch(&g_st, g_plan, now);
    TEST_ASSERT_FALSE(nx.found);
    ctl_summary_t sm = ctl_summarize(&g_st, g_plan, now, 24 * 3600);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 3.25f, sm.on_hours); /* 20:45..24:00 */
    TEST_ASSERT_TRUE(sm.truncated);
}

static void test_mockup_manual_off_override(void)
{
    /* At 20:50 the user switches OFF by hand in AUTO. The ON decision is already applied, the
     * next crossing (01:30) is OFF, and no price <= 10 follows: OFF for all known prices. */
    load_mockup(192);
    ctl_state_t s;
    bool plug;
    run_history(84, &s, &plug);
    plug = false;
    ctl_manual_switch(CTL_MODE_AUTO, &s);
    ps_utc_t now = SLOT(83) + MINS(5);
    ctl_plan(CTL_MODE_AUTO, &THR, &s, plug, &g_st, now, g_plan);
    assert_plan_range(0, 83, -1);
    assert_plan_range(83, 192, 0);
    TEST_ASSERT_FALSE(ctl_next_switch(&g_st, g_plan, now).found);
    ctl_summary_t sm = ctl_summarize(&g_st, g_plan, now, 24 * 3600);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, sm.on_hours);
    TEST_ASSERT_TRUE(isnan(sm.avg_on_price));

    /* The user switches back ON at 26.11 00:10: the plan is ON until 01:30 again. */
    plug = true;
    now = SLOT(96) + MINS(10);
    ctl_plan(CTL_MODE_AUTO, &THR, &s, plug, &g_st, now, g_plan);
    assert_plan_range(0, 96, -1);
    assert_plan_range(96, 102, 1);
    assert_plan_range(102, 192, 0);
    ctl_next_t nx = ctl_next_switch(&g_st, g_plan, now);
    TEST_ASSERT_TRUE(nx.found && !nx.on && nx.at == SLOT(102));
}

static void test_mockup_manual_mode(void)
{
    load_mockup(192);
    ctl_state_t s;
    ctl_state_init(&s);
    memset(g_plan, 0x55, sizeof g_plan);
    ctl_plan(CTL_MODE_MANUAL, &THR, &s, true, &g_st, SLOT(83), g_plan);
    assert_plan_range(0, 192, -1);
    TEST_ASSERT_FALSE(ctl_next_switch(&g_st, g_plan, SLOT(83)).found);
    ctl_summary_t sm = ctl_summarize(&g_st, g_plan, SLOT(83), 24 * 3600);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, sm.on_hours);
    TEST_ASSERT_TRUE(isnan(sm.avg_on_price));
    TEST_ASSERT_FALSE(sm.truncated);
}

/* ---- small hand-made cases ---------------------------------------------------------------- */

static void make_store(const float *p, int n, ps_utc_t base)
{
    memset(&g_st, 0, sizeof g_st);
    for (int i = 0; i < n; i++) {
        g_st.s[i].start = base + (ps_utc_t)i * PS_SLOT_SEC;
        g_st.s[i].price = p[i];
    }
    g_st.n = n;
}

static void test_plan_past_boundaries(void)
{
    const float p[] = { 5, 25, 5, 25 };
    make_store(p, 4, SLOT(0));
    ctl_state_t s;
    ctl_state_init(&s);
    /* now exactly at the start of slot 1: slot 0 ended (end <= now), slot 1 is current */
    ctl_plan(CTL_MODE_AUTO, &THR, &s, true, &g_st, SLOT(1), g_plan);
    TEST_ASSERT_EQUAL_INT(-1, g_plan[0]);
    TEST_ASSERT_EQUAL_INT(0, g_plan[1]);
    TEST_ASSERT_EQUAL_INT(1, g_plan[2]);
    TEST_ASSERT_EQUAL_INT(0, g_plan[3]);
    /* one second before: slot 0 is current */
    ctl_plan(CTL_MODE_AUTO, &THR, &s, false, &g_st, SLOT(1) - 1, g_plan);
    TEST_ASSERT_EQUAL_INT(1, g_plan[0]);
    /* after all prices: everything -1 */
    ctl_plan(CTL_MODE_AUTO, &THR, &s, false, &g_st, SLOT(4), g_plan);
    assert_plan_range(0, 4, -1);
    /* before all prices: all simulated */
    ctl_plan(CTL_MODE_AUTO, &THR, &s, false, &g_st, SLOT(0) - 3600, g_plan);
    TEST_ASSERT_EQUAL_INT(1, g_plan[0]);
}

static void test_plan_uses_last_applied_and_plug(void)
{
    const float p[] = { 15, 5, 15, 25, 15 };
    make_store(p, 5, SLOT(0));
    ctl_state_t s = { .last_applied = 1, .override = true };
    /* override: plug OFF, ON already applied -> stays OFF through the ON slot, OFF edge no-op */
    ctl_plan(CTL_MODE_AUTO, &THR, &s, false, &g_st, SLOT(0), g_plan);
    assert_plan_range(0, 5, 0);
    /* plug ON with ON applied: ON until the OFF slot */
    ctl_plan(CTL_MODE_AUTO, &THR, &s, true, &g_st, SLOT(0), g_plan);
    const int8_t want1[] = { 1, 1, 1, 0, 0 };
    TEST_ASSERT_EQUAL_INT8_ARRAY(want1, g_plan, 5);
    /* nothing applied yet, plug ON: KEEP keeps ON, the ON slot changes nothing, OFF switches */
    ctl_state_init(&s);
    ctl_plan(CTL_MODE_AUTO, &THR, &s, true, &g_st, SLOT(0), g_plan);
    TEST_ASSERT_EQUAL_INT8_ARRAY(want1, g_plan, 5);
    /* OFF applied but plug ON (override ON): stays ON, the ON slot is adopted, OFF later */
    s.last_applied = 0;
    ctl_plan(CTL_MODE_AUTO, &THR, &s, true, &g_st, SLOT(0), g_plan);
    TEST_ASSERT_EQUAL_INT8_ARRAY(want1, g_plan, 5);
    /* s == NULL is treated as "nothing applied" */
    ctl_plan(CTL_MODE_AUTO, &THR, NULL, false, &g_st, SLOT(0), g_plan);
    const int8_t want2[] = { 0, 1, 1, 0, 0 };
    TEST_ASSERT_EQUAL_INT8_ARRAY(want2, g_plan, 5);
}

static void test_plan_nan_and_gap(void)
{
    const float p[] = { 5, NAN, 25, NAN, 15 };
    make_store(p, 5, SLOT(0));
    g_st.s[3].start = SLOT(10); /* gap of 7 slots before slot 3 */
    g_st.s[4].start = SLOT(11);
    ctl_state_t s;
    ctl_state_init(&s);
    ctl_plan(CTL_MODE_AUTO, &THR, &s, false, &g_st, SLOT(0), g_plan);
    const int8_t want[] = { 1, 1, 0, 0, 0 };
    TEST_ASSERT_EQUAL_INT8_ARRAY(want, g_plan, 5);
    /* now inside the gap: no current slot -> next switch unknown */
    TEST_ASSERT_FALSE(ctl_next_switch(&g_st, g_plan, SLOT(5)).found);
    /* now in slot 0: next switch is slot 2 (the NaN slot 1 does not switch) */
    ctl_next_t nx = ctl_next_switch(&g_st, g_plan, SLOT(0));
    TEST_ASSERT_TRUE(nx.found && !nx.on && nx.at == SLOT(2));
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 25.0f, nx.price);
    /* summary: NaN slot 1 is ON time but not part of the mean */
    ctl_summary_t sm = ctl_summarize(&g_st, g_plan, SLOT(0), 3600);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.5f, sm.on_hours);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 5.0f, sm.avg_on_price);
    TEST_ASSERT_FALSE(sm.truncated); /* last slot ends at SLOT(12) > SLOT(4) */
}

static void test_next_switch_edges(void)
{
    const float p[] = { 5, 5, 25 };
    make_store(p, 3, SLOT(0));
    ctl_state_t s;
    ctl_state_init(&s);
    ctl_plan(CTL_MODE_AUTO, &THR, &s, true, &g_st, SLOT(0), g_plan);
    /* before the first slot / after the last: no current slot */
    TEST_ASSERT_FALSE(ctl_next_switch(&g_st, g_plan, SLOT(0) - 1).found);
    TEST_ASSERT_FALSE(ctl_next_switch(&g_st, g_plan, SLOT(3)).found);
    /* in the last slot: nothing after it */
    TEST_ASSERT_FALSE(ctl_next_switch(&g_st, g_plan, SLOT(2) + 10).found);
    /* last second of slot 0: next is slot 2 */
    ctl_next_t nx = ctl_next_switch(&g_st, g_plan, SLOT(0) + 899);
    TEST_ASSERT_TRUE(nx.found && !nx.on && nx.at == SLOT(2));
    /* NULL / empty */
    TEST_ASSERT_FALSE(ctl_next_switch(&g_st, NULL, SLOT(0)).found);
    TEST_ASSERT_FALSE(ctl_next_switch(NULL, g_plan, SLOT(0)).found);
    pr_store_t empty = { .n = 0 };
    TEST_ASSERT_FALSE(ctl_next_switch(&empty, g_plan, SLOT(0)).found);
    TEST_ASSERT_TRUE(isnan(ctl_next_switch(&empty, g_plan, SLOT(0)).price));
}

static void test_summary_window_clipping(void)
{
    const float p[] = { 5, 6, 7, 8, 9, 10, 11, 12 }; /* plan: all ON, 2 h */
    make_store(p, 8, SLOT(0));
    ctl_state_t s;
    ctl_state_init(&s);
    ctl_plan(CTL_MODE_AUTO, &THR, &s, false, &g_st, SLOT(0) + 300, g_plan);
    assert_plan_range(0, 8, 1);
    /* [00:05, 01:05): the current slot counts from now, the last one up to the window end */
    ctl_summary_t sm = ctl_summarize(&g_st, g_plan, SLOT(0) + 300, 3600);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 1.0f, sm.on_hours);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, (5 + 6 + 7 + 8 + 9) / 5.0f, sm.avg_on_price);
    TEST_ASSERT_FALSE(sm.truncated);
    /* window reaching exactly the end of prices: not truncated; one second more: truncated */
    sm = ctl_summarize(&g_st, g_plan, SLOT(0) + 300, 2 * 3600 - 300);
    TEST_ASSERT_FALSE(sm.truncated);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 2.0f - 300.0f / 3600.0f, sm.on_hours);
    sm = ctl_summarize(&g_st, g_plan, SLOT(0) + 300, 2 * 3600 - 299);
    TEST_ASSERT_TRUE(sm.truncated);
    /* zero / negative window, empty store, NULL plan */
    sm = ctl_summarize(&g_st, g_plan, SLOT(0), 0);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, sm.on_hours);
    TEST_ASSERT_TRUE(isnan(sm.avg_on_price));
    sm = ctl_summarize(&g_st, g_plan, SLOT(0), -100);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, sm.on_hours);
    pr_store_t empty = { .n = 0 };
    sm = ctl_summarize(&empty, g_plan, SLOT(0), 3600);
    TEST_ASSERT_TRUE(sm.truncated);
    TEST_ASSERT_TRUE(isnan(sm.avg_on_price));
    sm = ctl_summarize(&g_st, NULL, SLOT(0), 3600);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, sm.on_hours);
}

static void test_plan_null_and_corrupt_store(void)
{
    ctl_state_t s;
    ctl_state_init(&s);
    ctl_plan(CTL_MODE_AUTO, &THR, &s, false, NULL, 0, g_plan);
    pr_store_t bad = { .n = -5 };
    ctl_plan(CTL_MODE_AUTO, &THR, &s, false, &bad, 0, g_plan);
    const float p[] = { 5 };
    make_store(p, 1, SLOT(0));
    ctl_plan(CTL_MODE_AUTO, &THR, &s, false, &g_st, SLOT(0), NULL);
    /* invalid thresholds: the AUTO plan keeps the plug state everywhere */
    const ctl_thr_t inv = { 30.0f, 10.0f };
    ctl_plan(CTL_MODE_AUTO, &inv, &s, true, &g_st, SLOT(0), g_plan);
    TEST_ASSERT_EQUAL_INT(1, g_plan[0]);
    ctl_plan(CTL_MODE_AUTO, NULL, &s, true, &g_st, SLOT(0), g_plan);
    TEST_ASSERT_EQUAL_INT(-1, g_plan[0]);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_mockup_2045_plug_on_next_off_0130);
    RUN_TEST(test_mockup_2044_next_on_2045);
    RUN_TEST(test_mockup_2050_partial_current_slot);
    RUN_TEST(test_mockup_today_only);
    RUN_TEST(test_mockup_manual_off_override);
    RUN_TEST(test_mockup_manual_mode);
    RUN_TEST(test_plan_past_boundaries);
    RUN_TEST(test_plan_uses_last_applied_and_plug);
    RUN_TEST(test_plan_nan_and_gap);
    RUN_TEST(test_next_switch_edges);
    RUN_TEST(test_summary_window_clipping);
    RUN_TEST(test_plan_null_and_corrupt_store);
    return UNITY_END();
}
