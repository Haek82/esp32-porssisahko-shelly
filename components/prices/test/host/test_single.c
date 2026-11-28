/* pr_parse_single_json (v2/price.json reply) and pr_set_slot. */
#include <math.h>
#include <string.h>

#include "pr.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

#define T0 (1795900500LL) /* multiple of 900 */

static float parse_ok(const char *j)
{
    float p = 0;
    TEST_ASSERT_EQUAL_INT_MESSAGE(PS_OK, pr_parse_single_json(j, strlen(j), &p), j);
    return p;
}

static void parse_bad(const char *j)
{
    float p = 7.5f;
    TEST_ASSERT_EQUAL_INT_MESSAGE(PS_ERR_PARSE, pr_parse_single_json(j, strlen(j), &p), j);
    TEST_ASSERT_EQUAL_FLOAT(7.5f, p);
}

static void test_parse(void)
{
    TEST_ASSERT_EQUAL_FLOAT(18.824f, parse_ok("{\"price\":18.824}"));
    TEST_ASSERT_EQUAL_FLOAT(-0.5f, parse_ok(" {\"price\": -0.5 } "));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, parse_ok("{\"price\":0}"));
    parse_bad("garbage");
    parse_bad("");
    parse_bad("{}");
    parse_bad("{\"cost\":1.0}");
    parse_bad("{\"price\":\"1.0\"}");
    parse_bad("{\"price\":null}");
    parse_bad("[1.0]");
    parse_bad("1.0");
    parse_bad("{\"price\":");
    float p;
    TEST_ASSERT_EQUAL_INT(PS_ERR_ARG, pr_parse_single_json(NULL, 0, &p));
}

static void test_set_order(void)
{
    pr_store_t st;
    pr_init(&st);
    TEST_ASSERT_EQUAL_INT(PS_OK, pr_set_slot(&st, T0 + 900, 2.0f));
    TEST_ASSERT_EQUAL_INT(PS_OK, pr_set_slot(&st, T0 + 3 * 900, 4.0f)); /* end */
    TEST_ASSERT_EQUAL_INT(PS_OK, pr_set_slot(&st, T0, 1.0f));           /* front */
    TEST_ASSERT_EQUAL_INT(PS_OK, pr_set_slot(&st, T0 + 2 * 900, 3.0f)); /* middle */
    TEST_ASSERT_EQUAL_INT(4, st.n);
    for (int i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_INT64(T0 + i * 900, st.s[i].start);
        TEST_ASSERT_EQUAL_FLOAT(i + 1.0f, st.s[i].price);
    }
    TEST_ASSERT_EQUAL_INT(PS_OK, pr_set_slot(&st, T0 + 900, -9.5f)); /* replace */
    TEST_ASSERT_EQUAL_INT(4, st.n);
    float p;
    TEST_ASSERT_TRUE(pr_price_at(&st, T0 + 900 + 5, &p));
    TEST_ASSERT_EQUAL_FLOAT(-9.5f, p);
}

static void test_set_full(void)
{
    pr_store_t st;
    pr_init(&st);
    for (int i = 0; i < PR_MAX_SLOTS; i++) {
        TEST_ASSERT_EQUAL_INT(PS_OK, pr_set_slot(&st, T0 + (ps_utc_t)(i + 10) * 900, (float)i));
    }
    TEST_ASSERT_EQUAL_INT(PR_MAX_SLOTS, st.n);
    /* older than everything: rejected, unchanged */
    TEST_ASSERT_EQUAL_INT(PS_ERR_FULL, pr_set_slot(&st, T0, 99.0f));
    TEST_ASSERT_EQUAL_INT64(T0 + 10 * 900, st.s[0].start);
    /* replace in a full store works */
    TEST_ASSERT_EQUAL_INT(PS_OK, pr_set_slot(&st, T0 + 10 * 900, 5.0f));
    TEST_ASSERT_EQUAL_INT(PR_MAX_SLOTS, st.n);
    /* newer: oldest dropped */
    TEST_ASSERT_EQUAL_INT(PS_OK, pr_set_slot(&st, T0 + (ps_utc_t)(PR_MAX_SLOTS + 10) * 900, 6.0f));
    TEST_ASSERT_EQUAL_INT(PR_MAX_SLOTS, st.n);
    TEST_ASSERT_EQUAL_INT64(T0 + 11 * 900, st.s[0].start);
    TEST_ASSERT_EQUAL_INT64(T0 + (ps_utc_t)(PR_MAX_SLOTS + 10) * 900, st.s[PR_MAX_SLOTS - 1].start);
    /* replace of the (new) oldest slot still works */
    TEST_ASSERT_EQUAL_INT(PS_OK, pr_set_slot(&st, T0 + 11 * 900, 1.5f));
    TEST_ASSERT_EQUAL_INT(PR_MAX_SLOTS, st.n);
}

static void test_set_unaligned(void)
{
    pr_store_t st;
    pr_init(&st);
    TEST_ASSERT_EQUAL_INT(PS_ERR_ARG, pr_set_slot(&st, T0 + 1, 1.0f));
    TEST_ASSERT_EQUAL_INT(PS_ERR_ARG, pr_set_slot(&st, T0 + 450, 1.0f));
    TEST_ASSERT_EQUAL_INT(PS_ERR_ARG, pr_set_slot(NULL, T0, 1.0f));
    TEST_ASSERT_EQUAL_INT(0, st.n);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_parse);
    RUN_TEST(test_set_order);
    RUN_TEST(test_set_full);
    RUN_TEST(test_set_unaligned);
    return UNITY_END();
}
