/* Host tests: ctl_evaluate edge triggering, override, settings change, MANUAL, retries. */
#include <math.h>
#include <stdio.h>

#include "ctl.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static const ctl_thr_t THR = { 10.0f, 20.0f };

/* A simulated plug + controller: one tick = evaluate, then (if sent and ok) switch + done. */
typedef struct {
    ctl_state_t s;
    bool        plug_on;
    int         sends;
} rig_t;

static void rig_init(rig_t *r, bool plug_on)
{
    ctl_state_init(&r->s);
    r->plug_on = plug_on;
    r->sends = 0;
}

/** One tick with a working plug. Returns the command. */
static ctl_cmd_t tick(rig_t *r, ctl_mode_t mode, float price)
{
    ctl_cmd_t c = ctl_evaluate(mode, &THR, &r->s, true, price, true, r->plug_on);
    if (c.send) {
        r->sends++;
        r->plug_on = c.on;
        ctl_command_done(&r->s, c.on);
    }
    return c;
}

static void manual(rig_t *r, ctl_mode_t mode, bool on)
{
    r->plug_on = on;
    ctl_manual_switch(mode, &r->s);
}

/* ---- basic table: one evaluate from a given state ----------------------------------------- */

typedef struct {
    int8_t last_applied;
    bool   plug_on;
    float  price;
    bool   send, on;       /* expected command */
    int8_t last_after;     /* expected last_applied afterwards (no ctl_command_done) */
} eval_case_t;

static void test_evaluate_table(void)
{
    const eval_case_t cases[] = {
        /* fresh state, decisive price: send when plug differs, else adopt silently */
        { -1, false, 5.0f, true, true, -1 },
        { -1, true, 5.0f, false, false, 1 },   /* already ON -> no send, last_applied = 1 */
        { -1, true, 25.0f, true, false, -1 },
        { -1, false, 25.0f, false, false, 0 }, /* already OFF */
        /* inclusive edges */
        { -1, false, 10.0f, true, true, -1 },
        { -1, true, 20.0f, true, false, -1 },
        { -1, false, 10.01f, false, false, -1 }, /* KEEP band: nothing at all */
        { -1, true, 19.99f, false, false, -1 },
        /* decision equals last_applied: never send, even if the plug differs (override) */
        { 1, false, 5.0f, false, false, 1 },
        { 0, true, 25.0f, false, false, 0 },
        { 1, true, 5.0f, false, false, 1 },
        /* edges: decision differs from last_applied */
        { 0, false, 5.0f, true, true, 0 },
        { 1, true, 25.0f, true, false, 1 },
        { 0, true, 5.0f, false, false, 1 },   /* user already switched ON by hand */
        { 1, false, 25.0f, false, false, 0 },
        /* KEEP band from any state */
        { 0, true, 15.0f, false, false, 0 },
        { 1, false, 15.0f, false, false, 1 },
        /* negative price */
        { 0, false, -1.5f, true, true, 0 },
        /* NaN / inf prices never switch */
        { -1, false, NAN, false, false, -1 },
        { 0, false, NAN, false, false, 0 },
        { 1, true, INFINITY, false, false, 1 },
        { 0, false, -INFINITY, false, false, 0 },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        ctl_state_t s = { .last_applied = cases[i].last_applied, .override = true };
        ctl_cmd_t c = ctl_evaluate(CTL_MODE_AUTO, &THR, &s, true, cases[i].price, true, cases[i].plug_on);
        char msg[48];
        snprintf(msg, sizeof msg, "case %u", (unsigned)i);
        TEST_ASSERT_EQUAL_MESSAGE(cases[i].send, c.send, msg);
        if (c.send) {
            TEST_ASSERT_EQUAL_MESSAGE(cases[i].on, c.on, msg);
        }
        TEST_ASSERT_EQUAL_INT_MESSAGE(cases[i].last_after, s.last_applied, msg);
        /* override is cleared only when last_applied changed without a command */
        bool adopted = cases[i].last_after != cases[i].last_applied;
        TEST_ASSERT_EQUAL_MESSAGE(!adopted, s.override, msg);
    }
}

/* ---- sequences ---------------------------------------------------------------------------- */

static void test_no_repeated_sends(void)
{
    rig_t r;
    rig_init(&r, false);
    TEST_ASSERT_TRUE(tick(&r, CTL_MODE_AUTO, 5.0f).send);
    for (int i = 0; i < 100; i++) {
        float p = (i % 3 == 0) ? 5.0f : (i % 3 == 1) ? 10.0f : 15.0f; /* ON, ON, KEEP */
        TEST_ASSERT_FALSE(tick(&r, CTL_MODE_AUTO, p).send);
    }
    TEST_ASSERT_EQUAL_INT(1, r.sends);
    TEST_ASSERT_TRUE(r.plug_on);

    /* plug reading lags (still reports OFF after a successful ON): no resend */
    ctl_cmd_t c = ctl_evaluate(CTL_MODE_AUTO, &THR, &r.s, true, 5.0f, true, false);
    TEST_ASSERT_FALSE(c.send);
}

static void test_hysteresis_sequence(void)
{
    /* price walk through the band; expected plug state after each tick */
    const float  prices[] = { 15, 12, 10, 11, 19.99f, 20, 25, 15, 10.01f, 10, 9, 20, 30, 20 };
    const bool   on[]     = { 0,  0,  1,  1,  1,      0,  0,  0,  0,      1,  1, 0,  0,  0 };
    const bool   sent[]   = { 0,  0,  1,  0,  0,      1,  0,  0,  0,      1,  0, 1,  0,  0 };
    rig_t r;
    rig_init(&r, false);
    for (size_t i = 0; i < sizeof prices / sizeof prices[0]; i++) {
        ctl_cmd_t c = tick(&r, CTL_MODE_AUTO, prices[i]);
        char msg[32];
        snprintf(msg, sizeof msg, "step %u", (unsigned)i);
        TEST_ASSERT_EQUAL_MESSAGE(sent[i], c.send, msg);
        TEST_ASSERT_EQUAL_MESSAGE(on[i], r.plug_on, msg);
    }
}

static void test_already_in_state_updates_last_applied(void)
{
    rig_t r;
    rig_init(&r, true);
    r.s.override = true;
    ctl_cmd_t c = tick(&r, CTL_MODE_AUTO, 3.0f);
    TEST_ASSERT_FALSE(c.send);
    TEST_ASSERT_EQUAL_INT(1, r.s.last_applied);
    TEST_ASSERT_FALSE(r.s.override);
    /* the user now switches OFF by hand: holds while the decision stays ON */
    manual(&r, CTL_MODE_AUTO, false);
    TEST_ASSERT_FALSE(tick(&r, CTL_MODE_AUTO, 3.0f).send);
    TEST_ASSERT_FALSE(r.plug_on);
}

static void test_manual_override_holds_until_next_crossing(void)
{
    rig_t r;
    rig_init(&r, false);
    TEST_ASSERT_TRUE(tick(&r, CTL_MODE_AUTO, 8.0f).send); /* ON */
    manual(&r, CTL_MODE_AUTO, false);                    /* user: OFF */
    TEST_ASSERT_TRUE(r.s.override);

    /* ON-band, KEEP-band, ON-band again: no crossing, the override holds */
    const float hold[] = { 8.0f, 5.0f, 15.0f, 19.99f, 10.0f, -2.0f, 12.0f };
    for (size_t i = 0; i < sizeof hold / sizeof hold[0]; i++) {
        TEST_ASSERT_FALSE(tick(&r, CTL_MODE_AUTO, hold[i]).send);
        TEST_ASSERT_FALSE(r.plug_on);
        TEST_ASSERT_TRUE(r.s.override);
    }
    /* next crossing is OFF: plug already OFF -> adopted silently, override cleared */
    TEST_ASSERT_FALSE(tick(&r, CTL_MODE_AUTO, 20.0f).send);
    TEST_ASSERT_EQUAL_INT(0, r.s.last_applied);
    TEST_ASSERT_FALSE(r.s.override);
    /* then the next ON crossing switches again */
    ctl_cmd_t c = tick(&r, CTL_MODE_AUTO, 9.0f);
    TEST_ASSERT_TRUE(c.send);
    TEST_ASSERT_TRUE(c.on);

    /* override the other way: user ON during an OFF period, crossing to ON is adopted */
    TEST_ASSERT_TRUE(tick(&r, CTL_MODE_AUTO, 21.0f).send); /* OFF */
    manual(&r, CTL_MODE_AUTO, true);
    TEST_ASSERT_FALSE(tick(&r, CTL_MODE_AUTO, 30.0f).send);
    TEST_ASSERT_TRUE(r.plug_on);
    TEST_ASSERT_FALSE(tick(&r, CTL_MODE_AUTO, 10.0f).send); /* ON crossing, already ON */
    TEST_ASSERT_FALSE(r.s.override);
    ctl_cmd_t c2 = tick(&r, CTL_MODE_AUTO, 20.0f);           /* OFF crossing: switches */
    TEST_ASSERT_TRUE(c2.send);
    TEST_ASSERT_FALSE(c2.on);
}

static void test_override_against_next_crossing_switches(void)
{
    rig_t r;
    rig_init(&r, false);
    TEST_ASSERT_TRUE(tick(&r, CTL_MODE_AUTO, 8.0f).send); /* ON */
    manual(&r, CTL_MODE_AUTO, false);                    /* OFF by hand */
    TEST_ASSERT_FALSE(tick(&r, CTL_MODE_AUTO, 25.0f).send); /* OFF crossing, already OFF */
    manual(&r, CTL_MODE_AUTO, true);                     /* ON by hand in the OFF period */
    TEST_ASSERT_FALSE(tick(&r, CTL_MODE_AUTO, 15.0f).send);
    TEST_ASSERT_TRUE(r.plug_on);
    ctl_cmd_t c = tick(&r, CTL_MODE_AUTO, 9.0f);           /* ON crossing, already ON */
    TEST_ASSERT_FALSE(c.send);
    TEST_ASSERT_EQUAL_INT(1, r.s.last_applied);
}

static void test_settings_change_reapplies(void)
{
    rig_t r;
    rig_init(&r, false);
    TEST_ASSERT_TRUE(tick(&r, CTL_MODE_AUTO, 8.0f).send); /* ON */
    manual(&r, CTL_MODE_AUTO, false);
    TEST_ASSERT_FALSE(tick(&r, CTL_MODE_AUTO, 8.0f).send);
    TEST_ASSERT_TRUE(r.s.override);

    ctl_settings_changed(&r.s);
    TEST_ASSERT_EQUAL_INT(-1, r.s.last_applied);
    TEST_ASSERT_FALSE(r.s.override);
    ctl_cmd_t c = tick(&r, CTL_MODE_AUTO, 8.0f); /* current price applied at once */
    TEST_ASSERT_TRUE(c.send);
    TEST_ASSERT_TRUE(c.on);
    TEST_ASSERT_EQUAL_INT(2, r.sends);

    /* settings change while the price is in the KEEP band: nothing until a crossing */
    ctl_settings_changed(&r.s);
    TEST_ASSERT_FALSE(tick(&r, CTL_MODE_AUTO, 15.0f).send);
    TEST_ASSERT_EQUAL_INT(-1, r.s.last_applied);
    TEST_ASSERT_TRUE(r.plug_on);
}

static void test_manual_mode_never_sends(void)
{
    const float prices[] = { 5, 25, 10, 20, -3, 50, NAN, 15 };
    for (int la = -1; la <= 1; la++) {
        ctl_state_t s = { .last_applied = (int8_t)la, .override = false };
        for (size_t i = 0; i < sizeof prices / sizeof prices[0]; i++) {
            for (int plug = 0; plug < 2; plug++) {
                ctl_cmd_t c = ctl_evaluate(CTL_MODE_MANUAL, &THR, &s, true, prices[i], true, plug != 0);
                TEST_ASSERT_FALSE(c.send);
                TEST_ASSERT_EQUAL_INT(la, s.last_applied); /* state untouched */
                TEST_ASSERT_FALSE(s.override);
            }
        }
    }
    /* manual switch in MANUAL mode is not an override */
    ctl_state_t s;
    ctl_state_init(&s);
    ctl_manual_switch(CTL_MODE_MANUAL, &s);
    TEST_ASSERT_FALSE(s.override);
    ctl_manual_switch(CTL_MODE_AUTO, &s);
    TEST_ASSERT_TRUE(s.override);
}

static void test_unknown_plug_or_price_does_nothing(void)
{
    ctl_state_t s;
    ctl_state_init(&s);
    /* no price */
    ctl_cmd_t c = ctl_evaluate(CTL_MODE_AUTO, &THR, &s, false, 5.0f, true, false);
    TEST_ASSERT_FALSE(c.send);
    TEST_ASSERT_EQUAL_INT(-1, s.last_applied);
    /* plug unknown: no send, last_applied untouched (even if plug_on happens to match) */
    c = ctl_evaluate(CTL_MODE_AUTO, &THR, &s, true, 5.0f, false, false);
    TEST_ASSERT_FALSE(c.send);
    c = ctl_evaluate(CTL_MODE_AUTO, &THR, &s, true, 5.0f, false, true);
    TEST_ASSERT_FALSE(c.send);
    TEST_ASSERT_EQUAL_INT(-1, s.last_applied);
    /* once known, the pending decision is applied */
    c = ctl_evaluate(CTL_MODE_AUTO, &THR, &s, true, 5.0f, true, false);
    TEST_ASSERT_TRUE(c.send);
    TEST_ASSERT_TRUE(c.on);
    /* invalid thresholds and NULL arguments */
    const ctl_thr_t bad = { 20.0f, 10.0f };
    ctl_state_init(&s);
    TEST_ASSERT_FALSE(ctl_evaluate(CTL_MODE_AUTO, &bad, &s, true, 5.0f, true, false).send);
    TEST_ASSERT_FALSE(ctl_evaluate(CTL_MODE_AUTO, &bad, &s, true, 25.0f, true, true).send);
    TEST_ASSERT_FALSE(ctl_evaluate(CTL_MODE_AUTO, NULL, &s, true, 5.0f, true, false).send);
    TEST_ASSERT_FALSE(ctl_evaluate(CTL_MODE_AUTO, &THR, NULL, true, 5.0f, true, false).send);
    TEST_ASSERT_FALSE(ctl_evaluate((ctl_mode_t)7, &THR, &s, true, 5.0f, true, false).send);
    TEST_ASSERT_EQUAL_INT(-1, s.last_applied);
}

static void test_failed_command_retries_next_tick(void)
{
    ctl_state_t s;
    ctl_state_init(&s);
    ctl_cmd_t c = ctl_evaluate(CTL_MODE_AUTO, &THR, &s, true, 5.0f, true, false);
    TEST_ASSERT_TRUE(c.send);
    /* command failed: no ctl_command_done -> same command next tick, and the one after */
    for (int i = 0; i < 3; i++) {
        c = ctl_evaluate(CTL_MODE_AUTO, &THR, &s, true, 5.0f, true, false);
        TEST_ASSERT_TRUE(c.send);
        TEST_ASSERT_TRUE(c.on);
        TEST_ASSERT_EQUAL_INT(-1, s.last_applied);
    }
    /* plug offline for a while: no command, still pending */
    c = ctl_evaluate(CTL_MODE_AUTO, &THR, &s, true, 5.0f, false, false);
    TEST_ASSERT_FALSE(c.send);
    /* command reached the plug although the reply was lost: next reading shows ON -> adopted */
    c = ctl_evaluate(CTL_MODE_AUTO, &THR, &s, true, 5.0f, true, true);
    TEST_ASSERT_FALSE(c.send);
    TEST_ASSERT_EQUAL_INT(1, s.last_applied);

    /* failure on an OFF edge after an applied ON, then the price falls back into the ON band
       before the retry: nothing to do any more (decision ON == last_applied) */
    c = ctl_evaluate(CTL_MODE_AUTO, &THR, &s, true, 25.0f, true, true);
    TEST_ASSERT_TRUE(c.send);
    TEST_ASSERT_FALSE(c.on);
    c = ctl_evaluate(CTL_MODE_AUTO, &THR, &s, true, 15.0f, true, true); /* KEEP: no retry */
    TEST_ASSERT_FALSE(c.send);
    c = ctl_evaluate(CTL_MODE_AUTO, &THR, &s, true, 25.0f, true, true); /* still OFF: retry */
    TEST_ASSERT_TRUE(c.send);
    c = ctl_evaluate(CTL_MODE_AUTO, &THR, &s, true, 5.0f, true, true);
    TEST_ASSERT_FALSE(c.send);
    TEST_ASSERT_EQUAL_INT(1, s.last_applied);
}

static void test_command_done_and_null_safety(void)
{
    ctl_state_t s = { .last_applied = -1, .override = true };
    ctl_command_done(&s, false);
    TEST_ASSERT_EQUAL_INT(0, s.last_applied);
    TEST_ASSERT_FALSE(s.override);
    ctl_command_done(&s, true);
    TEST_ASSERT_EQUAL_INT(1, s.last_applied);
    ctl_command_done(NULL, true);
    ctl_manual_switch(CTL_MODE_AUTO, NULL);
    ctl_settings_changed(NULL);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_evaluate_table);
    RUN_TEST(test_no_repeated_sends);
    RUN_TEST(test_hysteresis_sequence);
    RUN_TEST(test_already_in_state_updates_last_applied);
    RUN_TEST(test_manual_override_holds_until_next_crossing);
    RUN_TEST(test_override_against_next_crossing_switches);
    RUN_TEST(test_settings_change_reapplies);
    RUN_TEST(test_manual_mode_never_sends);
    RUN_TEST(test_unknown_plug_or_price_does_nothing);
    RUN_TEST(test_failed_command_retries_next_tick);
    RUN_TEST(test_command_done_and_null_safety);
    return UNITY_END();
}
