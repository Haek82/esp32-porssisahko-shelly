/* Host tests: ctl_thr_valid, ctl_decide, ctl_state_init (table driven). */
#include <math.h>
#include <stdio.h>

#include "ctl.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

/* ---- ctl_thr_valid ------------------------------------------------------------------------ */

typedef struct {
    float on_below, off_above;
    bool  valid;
} thr_case_t;

static void test_thr_valid_table(void)
{
    const thr_case_t cases[] = {
        { 10.0f, 20.0f, true },
        { 10.0f, 10.0f, true },               /* equal is allowed */
        { -5.0f, 0.0f, true },                /* negative prices */
        { CTL_THR_MIN, CTL_THR_MAX, true },   /* inclusive range ends */
        { CTL_THR_MIN, CTL_THR_MIN, true },
        { CTL_THR_MAX, CTL_THR_MAX, true },
        { 20.0f, 10.0f, false },              /* on_below > off_above */
        { 10.5f, 10.0f, false },
        { -50.5f, 10.0f, false },             /* below MIN */
        { 10.0f, 200.5f, false },             /* above MAX */
        { NAN, 20.0f, false },
        { 10.0f, NAN, false },
        { NAN, NAN, false },
        { INFINITY, INFINITY, false },
        { -INFINITY, 20.0f, false },
        { 10.0f, INFINITY, false },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        ctl_thr_t t = { cases[i].on_below, cases[i].off_above };
        char msg[64];
        snprintf(msg, sizeof msg, "case %u", (unsigned)i);
        TEST_ASSERT_EQUAL_MESSAGE(cases[i].valid, ctl_thr_valid(&t), msg);
    }
    TEST_ASSERT_FALSE(ctl_thr_valid(NULL));
}

/* ---- ctl_decide --------------------------------------------------------------------------- */

typedef struct {
    float          on_below, off_above, price;
    ctl_decision_t want;
} dec_case_t;

static void test_decide_table(void)
{
    const dec_case_t cases[] = {
        /* thresholds 10 / 20: inclusive edges */
        { 10, 20, 9.99f, CTL_ON },
        { 10, 20, 10.0f, CTL_ON },   /* == on_below -> ON */
        { 10, 20, 10.01f, CTL_KEEP },
        { 10, 20, 15.0f, CTL_KEEP },
        { 10, 20, 19.99f, CTL_KEEP },
        { 10, 20, 20.0f, CTL_OFF },  /* == off_above -> OFF */
        { 10, 20, 20.01f, CTL_OFF },
        { 10, 20, 44.19f, CTL_OFF },
        { 10, 20, -0.01f, CTL_ON },  /* negative prices */
        { 10, 20, -3.5f, CTL_ON },
        { 10, 20, 0.0f, CTL_ON },
        /* negative thresholds */
        { -2, 0, -2.0f, CTL_ON },
        { -2, 0, -1.99f, CTL_KEEP },
        { -2, 0, -0.01f, CTL_KEEP },
        { -2, 0, 0.0f, CTL_OFF },
        { -2, 0, 5.0f, CTL_OFF },
        { -2, 0, -10.0f, CTL_ON },
        /* equal thresholds: no KEEP band; the shared value is ON (ON is checked first) */
        { 15, 15, 14.99f, CTL_ON },
        { 15, 15, 15.0f, CTL_ON },
        { 15, 15, 15.01f, CTL_OFF },
        /* values seen in real data (float parsing of "18.83" equals 18.83f) */
        { 18.83f, 18.83f, 18.83f, CTL_ON },
        { 18.82f, 18.83f, 18.83f, CTL_OFF },
        { 18.82f, 18.83f, 18.82f, CTL_ON },
        /* range ends */
        { CTL_THR_MIN, CTL_THR_MAX, -50.0f, CTL_ON },
        { CTL_THR_MIN, CTL_THR_MAX, 200.0f, CTL_OFF },
        { CTL_THR_MIN, CTL_THR_MAX, 0.0f, CTL_KEEP },
        /* bad prices never switch */
        { 10, 20, NAN, CTL_KEEP },
        { 10, 20, INFINITY, CTL_KEEP },
        { 10, 20, -INFINITY, CTL_KEEP },
        /* invalid thresholds never switch */
        { 20, 10, 5.0f, CTL_KEEP },
        { 20, 10, 25.0f, CTL_KEEP },
        { 20, 10, 15.0f, CTL_KEEP },
        { NAN, 20, 5.0f, CTL_KEEP },
        { 10, NAN, 25.0f, CTL_KEEP },
        { -60, 20, -70.0f, CTL_KEEP },
        { 10, 250, 300.0f, CTL_KEEP },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        ctl_thr_t t = { cases[i].on_below, cases[i].off_above };
        char msg[96];
        snprintf(msg, sizeof msg, "case %u: thr %.2f/%.2f price %.2f", (unsigned)i,
                 (double)cases[i].on_below, (double)cases[i].off_above, (double)cases[i].price);
        TEST_ASSERT_EQUAL_INT_MESSAGE(cases[i].want, ctl_decide(cases[i].price, &t), msg);
    }
    TEST_ASSERT_EQUAL_INT(CTL_KEEP, ctl_decide(5.0f, NULL));
}

/* Sweep: around both thresholds the decision changes exactly at the threshold value. */
static void test_decide_sweep_monotonic(void)
{
    const ctl_thr_t t = { 7.5f, 12.5f };
    for (int c = -200; c <= 400; c++) { /* -2.00 .. 4.00 * 5 in 0.05 c steps */
        float p = (float)c * 0.05f;
        ctl_decision_t d = ctl_decide(p, &t);
        ctl_decision_t want = p <= 7.5f ? CTL_ON : p >= 12.5f ? CTL_OFF : CTL_KEEP;
        TEST_ASSERT_EQUAL_INT(want, d);
    }
}

static void test_state_init(void)
{
    ctl_state_t s = { .last_applied = 1, .override = true };
    ctl_state_init(&s);
    TEST_ASSERT_EQUAL_INT(-1, s.last_applied);
    TEST_ASSERT_FALSE(s.override);
    ctl_state_init(NULL); /* must not crash */
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_thr_valid_table);
    RUN_TEST(test_decide_table);
    RUN_TEST(test_decide_sweep_monotonic);
    RUN_TEST(test_state_init);
    return UNITY_END();
}
