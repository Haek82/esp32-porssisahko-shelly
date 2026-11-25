#include <math.h>
#include <stdio.h>
#include <string.h>

#include "pr.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

#define T0 1795561200LL /* 2026-11-24T23:00:00Z, hour-aligned */

static void fmt_iso(char *buf, size_t n, ps_utc_t t)
{
    /* civil-from-days (independent of pr.c) */
    int64_t z = t / 86400 + 719468;
    int     sod = (int)(t % 86400);
    int64_t era = z / 146097;
    int     doe = (int)(z - era * 146097);
    int     yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int     y = yoe + (int)era * 400;
    int     doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int     mp = (5 * doy + 2) / 153;
    int     d = doy - (153 * mp + 2) / 5 + 1;
    int     m = mp < 10 ? mp + 3 : mp - 9;
    if (m <= 2) y++;
    snprintf(buf, n, "%04d-%02d-%02dT%02d:%02d:%02d.000Z", y, m, d, sod / 3600, sod / 60 % 60, sod % 60);
}

/** Build {"prices":[...]} with count slots from `start`, price = base + i*step (descending order like the API). */
static char json_buf[32768];
static const char *mk_json(ps_utc_t start, int count, float base, float step, int span_sec)
{
    size_t o = 0;
    o += (size_t)snprintf(json_buf + o, sizeof json_buf - o, "{\"prices\":[");
    for (int i = count - 1; i >= 0; i--) {
        char a[32], b[32];
        fmt_iso(a, sizeof a, start + (ps_utc_t)i * span_sec);
        fmt_iso(b, sizeof b, start + (ps_utc_t)i * span_sec + span_sec - 1);
        o += (size_t)snprintf(json_buf + o, sizeof json_buf - o,
                              "%s{\"price\":%.3f,\"startDate\":\"%s\",\"endDate\":\"%s\"}", i == count - 1 ? "" : ",",
                              (double)(base + (float)i * step), a, b);
    }
    snprintf(json_buf + o, sizeof json_buf - o, "]}");
    return json_buf;
}

static ps_err_t merge(pr_store_t *st, const char *j, ps_utc_t drop, int *np)
{
    return pr_merge_json(st, j, strlen(j), drop, np);
}

static void check_sorted(const pr_store_t *st)
{
    for (int i = 1; i < st->n; i++) TEST_ASSERT_TRUE(st->s[i - 1].start < st->s[i].start);
}

static void test_init_empty(void)
{
    pr_store_t st;
    memset(&st, 0xAA, sizeof st);
    pr_init(&st);
    TEST_ASSERT_EQUAL_INT(0, st.n);
    TEST_ASSERT_EQUAL_INT64(0, pr_first_start(&st));
    TEST_ASSERT_EQUAL_INT64(0, pr_last_end(&st));
    TEST_ASSERT_EQUAL_INT(-1, pr_index_at(&st, T0));
    float p;
    TEST_ASSERT_FALSE(pr_price_at(&st, T0, &p));
}

static void test_basic_merge_sorted(void)
{
    pr_store_t st;
    pr_init(&st);
    int np = -1;
    TEST_ASSERT_EQUAL(PS_OK, merge(&st, mk_json(T0, 8, 1.0f, 1.0f, 900), 0, &np));
    TEST_ASSERT_EQUAL_INT(8, np);
    TEST_ASSERT_EQUAL_INT(8, st.n);
    check_sorted(&st);
    TEST_ASSERT_EQUAL_INT64(T0, pr_first_start(&st));
    TEST_ASSERT_EQUAL_INT64(T0 + 8 * 900, pr_last_end(&st));
    TEST_ASSERT_EQUAL_FLOAT(1.0f, st.s[0].price);
    TEST_ASSERT_EQUAL_FLOAT(8.0f, st.s[7].price);
}

static void test_replace_and_insert(void)
{
    pr_store_t st;
    pr_init(&st);
    merge(&st, mk_json(T0 + 4 * 900, 4, 10.0f, 1.0f, 900), 0, NULL); /* slots 4..7 */
    merge(&st, mk_json(T0, 6, 50.0f, 1.0f, 900), 0, NULL);          /* slots 0..5: inserts 0..3, replaces 4,5 */
    TEST_ASSERT_EQUAL_INT(8, st.n);
    check_sorted(&st);
    TEST_ASSERT_EQUAL_FLOAT(50.0f, st.s[0].price);
    TEST_ASSERT_EQUAL_FLOAT(54.0f, st.s[4].price); /* replaced */
    TEST_ASSERT_EQUAL_FLOAT(55.0f, st.s[5].price); /* replaced */
    TEST_ASSERT_EQUAL_FLOAT(12.0f, st.s[6].price); /* untouched */
    TEST_ASSERT_EQUAL_FLOAT(13.0f, st.s[7].price);
    /* insert in the middle of a gap */
    pr_init(&st);
    merge(&st, mk_json(T0, 2, 1.0f, 1.0f, 900), 0, NULL);
    merge(&st, mk_json(T0 + 6 * 900, 2, 7.0f, 1.0f, 900), 0, NULL);
    merge(&st, mk_json(T0 + 3 * 900, 1, 4.0f, 1.0f, 900), 0, NULL);
    TEST_ASSERT_EQUAL_INT(5, st.n);
    check_sorted(&st);
    TEST_ASSERT_EQUAL_INT64(T0 + 3 * 900, st.s[2].start);
}

static void test_drop_before(void)
{
    pr_store_t st;
    pr_init(&st);
    merge(&st, mk_json(T0, 8, 1.0f, 1.0f, 900), T0 + 2 * 900, NULL); /* slots 0,1 end at or before */
    TEST_ASSERT_EQUAL_INT(6, st.n);
    TEST_ASSERT_EQUAL_INT64(T0 + 2 * 900, pr_first_start(&st));
    /* mid-slot: slot is kept while it still ends after drop_before */
    merge(&st, mk_json(T0, 8, 1.0f, 1.0f, 900), T0 + 3 * 900 + 1, NULL);
    TEST_ASSERT_EQUAL_INT64(T0 + 3 * 900, pr_first_start(&st));
    /* drop_before 0 drops nothing */
    pr_init(&st);
    merge(&st, mk_json(T0, 4, 1.0f, 1.0f, 900), 0, NULL);
    TEST_ASSERT_EQUAL_INT(4, st.n);
    /* drop everything */
    merge(&st, mk_json(T0, 4, 1.0f, 1.0f, 900), T0 + 100000, NULL);
    TEST_ASSERT_EQUAL_INT(0, st.n);
}

static void test_overflow_drops_oldest(void)
{
    pr_store_t st;
    pr_init(&st);
    merge(&st, mk_json(T0, 200, 0.0f, 1.0f, 900), 0, NULL);
    merge(&st, mk_json(T0 + 200 * 900, 200, 200.0f, 1.0f, 900), 0, NULL);
    TEST_ASSERT_EQUAL_INT(PR_MAX_SLOTS, st.n);
    check_sorted(&st);
    TEST_ASSERT_EQUAL_INT64(T0 + (400 - PR_MAX_SLOTS) * 900LL, pr_first_start(&st));
    TEST_ASSERT_EQUAL_INT64(T0 + 400 * 900LL, pr_last_end(&st));
    TEST_ASSERT_EQUAL_FLOAT((float)(400 - PR_MAX_SLOTS), st.s[0].price);
    /* an older slot than everything in a full store is simply not kept */
    merge(&st, mk_json(T0, 1, 999.0f, 0.0f, 900), 0, NULL);
    TEST_ASSERT_EQUAL_INT(PR_MAX_SLOTS, st.n);
    TEST_ASSERT_EQUAL_INT64(T0 + (400 - PR_MAX_SLOTS) * 900LL, pr_first_start(&st));
    /* replacing in a full store keeps size */
    merge(&st, mk_json(T0 + 399 * 900LL, 1, 777.0f, 0.0f, 900), 0, NULL);
    TEST_ASSERT_EQUAL_INT(PR_MAX_SLOTS, st.n);
    TEST_ASSERT_EQUAL_FLOAT(777.0f, st.s[PR_MAX_SLOTS - 1].price);
}

static void test_malformed_leaves_store_unchanged(void)
{
    pr_store_t st, ref;
    pr_init(&st);
    merge(&st, mk_json(T0, 8, 1.0f, 1.0f, 900), 0, NULL);
    ref = st;
    static const char *const bad[] = {
        "", "not json", "{", "[]", "{}", "{\"prices\":5}", "{\"prices\":{}}", "{\"price\":[]}", "[{\"prices\":[]}]",
        "null", "\"prices\"",
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        int np = 99;
        TEST_ASSERT_EQUAL_MESSAGE(PS_ERR_PARSE, merge(&st, bad[i], T0 + 100000, &np), bad[i]);
        TEST_ASSERT_EQUAL_INT(0, np);
        TEST_ASSERT_EQUAL_INT(ref.n, st.n);
        TEST_ASSERT_EQUAL_MEMORY(&ref, &st, sizeof st);
    }
    TEST_ASSERT_EQUAL(PS_ERR_ARG, pr_merge_json(&st, NULL, 0, 0, NULL));
    TEST_ASSERT_EQUAL(PS_ERR_ARG, pr_merge_json(NULL, "{}", 2, 0, NULL));
}

static void test_bad_entries_ignored(void)
{
    pr_store_t st;
    pr_init(&st);
    const char *j =
        "{\"prices\":["
        "{\"price\":1.5,\"startDate\":\"2026-11-25T00:00:00.000Z\"},"        /* ok (no endDate) */
        "{\"price\":\"2.5\",\"startDate\":\"2026-11-25T00:15:00.000Z\"},"    /* non-numeric price */
        "{\"startDate\":\"2026-11-25T00:30:00.000Z\"},"                      /* no price */
        "{\"price\":3.5},"                                                   /* no startDate */
        "{\"price\":4.5,\"startDate\":\"yesterday\"},"                       /* invalid date */
        "{\"price\":5.5,\"startDate\":12345},"                               /* date not a string */
        "{\"price\":null,\"startDate\":\"2026-11-25T01:00:00.000Z\"},"       /* null price */
        "42,\"x\",null,"                                                     /* junk elements */
        "{\"price\":-6.25,\"startDate\":\"2026-11-25T01:15:00.000Z\"}"       /* negative ok */
        "]}";
    int np = -1;
    TEST_ASSERT_EQUAL(PS_OK, merge(&st, j, 0, &np));
    TEST_ASSERT_EQUAL_INT(2, np);
    TEST_ASSERT_EQUAL_INT(2, st.n);
    TEST_ASSERT_EQUAL_FLOAT(1.5f, st.s[0].price);
    TEST_ASSERT_EQUAL_FLOAT(-6.25f, st.s[1].price);
    /* empty array is valid and changes nothing */
    TEST_ASSERT_EQUAL(PS_OK, merge(&st, "{\"prices\":[]}", 0, &np));
    TEST_ASSERT_EQUAL_INT(0, np);
    TEST_ASSERT_EQUAL_INT(2, st.n);
    /* len limits what is parsed */
    const char *two = "{\"prices\":[]}garbage";
    TEST_ASSERT_EQUAL(PS_OK, pr_merge_json(&st, two, 13, 0, NULL));
}

static void test_hourly_slots_expanded(void)
{
    pr_store_t st;
    pr_init(&st);
    /* API variant with 60-min slots: each becomes four 15-min slots */
    int np = 0;
    TEST_ASSERT_EQUAL(PS_OK, merge(&st, mk_json(T0, 3, 10.0f, 5.0f, 3600), 0, &np));
    TEST_ASSERT_EQUAL_INT(12, np);
    TEST_ASSERT_EQUAL_INT(12, st.n);
    check_sorted(&st);
    TEST_ASSERT_EQUAL_INT64(T0 + 3 * 3600, pr_last_end(&st));
    float p;
    TEST_ASSERT_TRUE(pr_price_at(&st, T0 + 3600 + 2700, &p));
    TEST_ASSERT_EQUAL_FLOAT(15.0f, p);
    TEST_ASSERT_TRUE(pr_price_at(&st, T0 + 3 * 3600 - 1, &p));
    TEST_ASSERT_EQUAL_FLOAT(20.0f, p);
}

static void test_index_boundaries(void)
{
    pr_store_t st;
    pr_init(&st);
    merge(&st, mk_json(T0, 4, 1.0f, 1.0f, 900), 0, NULL);
    float p = 0;
    TEST_ASSERT_EQUAL_INT(-1, pr_index_at(&st, T0 - 1));
    TEST_ASSERT_FALSE(pr_price_at(&st, T0 - 1, &p));
    TEST_ASSERT_EQUAL_INT(0, pr_index_at(&st, T0));
    TEST_ASSERT_EQUAL_INT(0, pr_index_at(&st, T0 + 899));
    TEST_ASSERT_EQUAL_INT(1, pr_index_at(&st, T0 + 900));
    TEST_ASSERT_EQUAL_INT(3, pr_index_at(&st, T0 + 4 * 900 - 1));
    TEST_ASSERT_EQUAL_INT(-1, pr_index_at(&st, T0 + 4 * 900));
    TEST_ASSERT_TRUE(pr_price_at(&st, T0 + 900, &p));
    TEST_ASSERT_EQUAL_FLOAT(2.0f, p);
    TEST_ASSERT_TRUE(pr_price_at(&st, T0, NULL)); /* NULL out is allowed */
    /* gap between slots */
    pr_init(&st);
    merge(&st, mk_json(T0, 1, 1.0f, 1.0f, 900), 0, NULL);
    merge(&st, mk_json(T0 + 3 * 900, 1, 2.0f, 1.0f, 900), 0, NULL);
    TEST_ASSERT_EQUAL_INT(-1, pr_index_at(&st, T0 + 900));
    TEST_ASSERT_EQUAL_INT(-1, pr_index_at(&st, T0 + 3 * 900 - 1));
    TEST_ASSERT_EQUAL_INT(1, pr_index_at(&st, T0 + 3 * 900));
}

static void test_negative_prices(void)
{
    pr_store_t st;
    pr_init(&st);
    merge(&st, mk_json(T0, 4, -3.0f, -0.5f, 900), 0, NULL);
    float p;
    TEST_ASSERT_TRUE(pr_price_at(&st, T0, &p));
    TEST_ASSERT_EQUAL_FLOAT(-3.0f, p);
    TEST_ASSERT_TRUE(pr_price_at(&st, T0 + 3 * 900, &p));
    TEST_ASSERT_EQUAL_FLOAT(-4.5f, p);
    float h[1];
    pr_hourly(&st, T0, 1, h);
    TEST_ASSERT_EQUAL_FLOAT(-3.75f, h[0]);
}

static void test_hourly_with_gaps(void)
{
    pr_store_t st;
    pr_init(&st);
    /* hour 0: 4 slots 1,2,3,4 -> 2.5 ; hour 1: nothing ; hour 2: only 2 slots 10,20 -> 15 ; hour 3: 1 slot 8 */
    merge(&st, mk_json(T0, 4, 1.0f, 1.0f, 900), 0, NULL);
    merge(&st, mk_json(T0 + 2 * 3600, 1, 10.0f, 0.0f, 900), 0, NULL);
    merge(&st, mk_json(T0 + 2 * 3600 + 900, 1, 20.0f, 0.0f, 900), 0, NULL);
    merge(&st, mk_json(T0 + 3 * 3600 + 2700, 1, 8.0f, 0.0f, 900), 0, NULL);
    float h[6];
    pr_hourly(&st, T0, 6, h);
    TEST_ASSERT_EQUAL_FLOAT(2.5f, h[0]);
    TEST_ASSERT_TRUE(isnan(h[1]));
    TEST_ASSERT_EQUAL_FLOAT(15.0f, h[2]);
    TEST_ASSERT_EQUAL_FLOAT(8.0f, h[3]);
    TEST_ASSERT_TRUE(isnan(h[4]));
    TEST_ASSERT_TRUE(isnan(h[5]));
    /* start before the data */
    pr_hourly(&st, T0 - 3600, 2, h);
    TEST_ASSERT_TRUE(isnan(h[0]));
    TEST_ASSERT_EQUAL_FLOAT(2.5f, h[1]);
    /* empty store, zero hours */
    pr_store_t e;
    pr_init(&e);
    pr_hourly(&e, T0, 2, h);
    TEST_ASSERT_TRUE(isnan(h[0]) && isnan(h[1]));
    h[0] = 5.0f;
    pr_hourly(&st, T0, 0, h);
    TEST_ASSERT_EQUAL_FLOAT(5.0f, h[0]);
}

static void test_utc_only_dst_irrelevant(void)
{
    /* Finnish DST change 2026-10-25 01:00Z: everything is UTC, hours are plain 3600 s blocks. */
    pr_store_t st;
    pr_init(&st);
    ps_utc_t base = 1792886400; /* 2026-10-25T00:00:00Z */
    merge(&st, mk_json(base, 16, 1.0f, 1.0f, 900), 0, NULL);
    float h[4];
    pr_hourly(&st, base, 4, h);
    TEST_ASSERT_EQUAL_FLOAT(2.5f, h[0]);
    TEST_ASSERT_EQUAL_FLOAT(6.5f, h[1]);
    TEST_ASSERT_EQUAL_FLOAT(10.5f, h[2]);
    TEST_ASSERT_EQUAL_FLOAT(14.5f, h[3]);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_init_empty);
    RUN_TEST(test_basic_merge_sorted);
    RUN_TEST(test_replace_and_insert);
    RUN_TEST(test_drop_before);
    RUN_TEST(test_overflow_drops_oldest);
    RUN_TEST(test_malformed_leaves_store_unchanged);
    RUN_TEST(test_bad_entries_ignored);
    RUN_TEST(test_hourly_slots_expanded);
    RUN_TEST(test_index_boundaries);
    RUN_TEST(test_negative_prices);
    RUN_TEST(test_hourly_with_gaps);
    RUN_TEST(test_utc_only_dst_irrelevant);
    return UNITY_END();
}
