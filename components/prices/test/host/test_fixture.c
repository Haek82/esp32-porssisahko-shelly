#include <math.h>
#include <stdio.h>
#include <string.h>

#include "fixtures/latest_prices_json.h"
#include "pr.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

/* Real API response: 192 slots, 2026-11-24T23:00Z .. 2026-11-26T22:45Z (descending in the JSON). */
#define FIX_FIRST 1795561200LL /* 2026-11-24T23:00:00Z */
#define FIX_LAST_END 1795733100LL + 900

static void test_real_fixture(void)
{
    pr_store_t st;
    pr_init(&st);
    int np = 0;
    TEST_ASSERT_EQUAL(PS_OK, pr_merge_json(&st, LATEST_PRICES_JSON, strlen(LATEST_PRICES_JSON), 0, &np));
    TEST_ASSERT_EQUAL_INT(192, np);
    TEST_ASSERT_EQUAL_INT(192, st.n);
    TEST_ASSERT_EQUAL_INT64(FIX_FIRST, pr_first_start(&st));
    TEST_ASSERT_EQUAL_INT64(FIX_LAST_END, pr_last_end(&st));
    for (int i = 1; i < st.n; i++) {
        TEST_ASSERT_EQUAL_INT64(PS_SLOT_SEC, st.s[i].start - st.s[i - 1].start); /* no gaps, ascending */
    }
    float p;
    TEST_ASSERT_TRUE(pr_price_at(&st, 1795733100, &p)); /* 2026-11-26T22:45Z, listed first in the JSON */
    TEST_ASSERT_EQUAL_FLOAT(21.071f, p);
    TEST_ASSERT_TRUE(pr_price_at(&st, FIX_FIRST + 10, &p)); /* 23:00Z, listed last */
    TEST_ASSERT_EQUAL_FLOAT(14.257f, p);
    float h[48];
    pr_hourly(&st, FIX_FIRST, 48, h);
    for (int i = 0; i < 48; i++) TEST_ASSERT_FALSE(isnan(h[i]));
    /* merging the same fetch again is idempotent */
    TEST_ASSERT_EQUAL(PS_OK, pr_merge_json(&st, LATEST_PRICES_JSON, strlen(LATEST_PRICES_JSON), 0, &np));
    TEST_ASSERT_EQUAL_INT(192, st.n);
}

/* Build a copy of the fixture shifted by shift_sec (dates rewritten) is overkill; instead cut the real
 * fixture into two overlapping "fetches" by filtering on startDate text. */
static size_t cut(char *out, size_t cap, const char *day_prefix_min, const char *day_prefix_max)
{
    /* Re-emit entries whose startDate lies in [min, max] (ISO strings compare lexicographically). */
    const char *p = LATEST_PRICES_JSON;
    size_t      o = 0;
    o += (size_t)snprintf(out + o, cap - o, "{\"prices\":[");
    int first = 1;
    while ((p = strstr(p, "{\"price\":")) != NULL) {
        const char *e = strchr(p, '}');
        char        obj[160];
        size_t      l = (size_t)(e - p) + 1;
        memcpy(obj, p, l);
        obj[l] = 0;
        const char *sd = strstr(obj, "\"startDate\":\"") + 13;
        char        sdate[25];
        memcpy(sdate, sd, 24);
        sdate[24] = 0;
        if (strcmp(sdate, day_prefix_min) >= 0 && strcmp(sdate, day_prefix_max) <= 0) {
            o += (size_t)snprintf(out + o, cap - o, "%s%s", first ? "" : ",", obj);
            first = 0;
        }
        p = e;
    }
    snprintf(out + o, cap - o, "]}");
    return strlen(out);
}

static char fetch_a[20000], fetch_b[20000];

static void test_two_overlapping_fetches_keep_first_finnish_hour(void)
{
    /* "Yesterday" fetch (24th 23:00Z .. 26th 22:45Z in the real data is two days; split it):
     * A = 2026-11-24T23:00Z .. 2026-11-25T22:45Z   (what yesterday's fetch gave)
     * B = 2026-11-25T23:00Z .. 2026-11-26T22:45Z   (today's fetch: starts 00:00 CET)
     * The Finnish day of 2026-11-26 runs from 2026-11-25T22:00Z; its first hour 22:00-23:00Z is
     * only in the store because earlier fetch A covered it. */
    cut(fetch_a, sizeof fetch_a, "2026-11-24T23:00:00.000Z", "2026-11-25T22:45:00.000Z");
    cut(fetch_b, sizeof fetch_b, "2026-11-25T22:00:00.000Z", "2026-11-26T22:45:00.000Z");
    pr_store_t st;
    pr_init(&st);
    int np = 0;
    ps_utc_t finnish_day_start = 1795557600LL + 86400; /* 2026-11-25T22:00:00Z */
    TEST_ASSERT_EQUAL(PS_OK, pr_merge_json(&st, fetch_a, strlen(fetch_a), finnish_day_start - 86400 - 86400, &np));
    TEST_ASSERT_EQUAL_INT(96, np);
    /* Now (during the 26th, Finnish): drop slots older than 24 h before now */
    ps_utc_t now = finnish_day_start + 3600 * 10;
    TEST_ASSERT_EQUAL(PS_OK, pr_merge_json(&st, fetch_b, strlen(fetch_b), now - 86400, &np));
    TEST_ASSERT_EQUAL_INT(100, np); /* B contains the 22:00Z hour too */
    float p;
    TEST_ASSERT_TRUE(pr_price_at(&st, finnish_day_start, &p));            /* 22:00Z, first Finnish hour */
    TEST_ASSERT_TRUE(pr_price_at(&st, finnish_day_start + 3599, &p));     /* 22:59:59Z */
    float h[24];
    pr_hourly(&st, finnish_day_start, 24, h);
    for (int i = 0; i < 24; i++) TEST_ASSERT_FALSE_MESSAGE(isnan(h[i]), "Finnish day hour missing");
    /* Without fetch A (only B) the hour 22:00-23:00Z is still there because B holds it, but the
     * 24 h history before now comes from A: */
    TEST_ASSERT_TRUE(pr_price_at(&st, now - 86400 + 60, &p));
    TEST_ASSERT_EQUAL_INT64(now - 86400 - (now - 86400) % 900, pr_first_start(&st));
    TEST_ASSERT_EQUAL_INT64(1795733100LL + 900, pr_last_end(&st));
    TEST_ASSERT_EQUAL_INT(st.n, (int)((pr_last_end(&st) - pr_first_start(&st)) / 900)); /* contiguous */
}

static void test_first_hour_only_from_previous_fetch(void)
{
    /* Today's fetch starting at 23:00Z (like the real API at 00:00 CET) lacks 22:00-23:00Z. */
    cut(fetch_a, sizeof fetch_a, "2026-11-24T23:00:00.000Z", "2026-11-25T22:45:00.000Z");
    cut(fetch_b, sizeof fetch_b, "2026-11-25T23:00:00.000Z", "2026-11-26T22:45:00.000Z");
    pr_store_t only_b;
    pr_init(&only_b);
    pr_merge_json(&only_b, fetch_b, strlen(fetch_b), 0, NULL);
    float p;
    TEST_ASSERT_FALSE(pr_price_at(&only_b, 1795557600LL + 86400, &p)); /* 22:00Z missing alone */
    pr_store_t st;
    pr_init(&st);
    pr_merge_json(&st, fetch_a, strlen(fetch_a), 0, NULL);
    pr_merge_json(&st, fetch_b, strlen(fetch_b), 1795557600LL + 86400 - 3600, NULL);
    TEST_ASSERT_TRUE(pr_price_at(&st, 1795557600LL + 86400, &p));      /* kept from A */
    TEST_ASSERT_TRUE(pr_price_at(&st, 1795557600LL + 86400 + 3599, &p));
    TEST_ASSERT_FALSE(pr_price_at(&st, 1795557600LL + 86400 - 3601, &p)); /* dropped by drop_before */
    TEST_ASSERT_EQUAL_INT64(1795557600LL + 86400 - 3600, pr_first_start(&st));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_real_fixture);
    RUN_TEST(test_two_overlapping_fetches_keep_first_finnish_hour);
    RUN_TEST(test_first_hour_only_from_previous_fetch);
    return UNITY_END();
}
