#include <stdio.h>

#include "pr.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static void ok(const char *s, ps_utc_t want)
{
    ps_utc_t t = -1;
    TEST_ASSERT_TRUE_MESSAGE(pr_parse_iso_utc(s, &t), s);
    TEST_ASSERT_EQUAL_INT64_MESSAGE(want, t, s);
}

static void bad(const char *s)
{
    ps_utc_t t = 0;
    TEST_ASSERT_FALSE_MESSAGE(pr_parse_iso_utc(s, &t), s);
}

static void test_epoch_and_known(void)
{
    ok("1970-01-01T00:00:00Z", 0);
    ok("1999-12-31T23:59:59.000Z", 946684799);
    ok("2000-01-01T00:00:00.000Z", 946684800);
    ok("2026-11-26T22:45:00.000Z", 1795733100);
}

static void test_leap_years(void)
{
    ok("2000-02-29T00:00:00Z", 951782400); /* divisible by 400: leap */
    ok("2000-03-01T00:00:00Z", 951868800);
    ok("2024-02-29T12:34:56Z", 1709210096);
    ok("2024-03-01T00:00:00Z", 1709251200);
    bad("2100-02-29T00:00:00Z"); /* divisible by 100 but not 400 */
    bad("2023-02-29T00:00:00Z");
    ok("2100-02-28T00:00:00Z", 4107456000);
    ok("2100-03-01T00:00:00Z", 4107542400);
}

static void test_year_boundary(void)
{
    ok("2026-12-31T23:59:59Z", 1798761599);
    ok("2027-01-01T00:00:00Z", 1798761600);
}

static void test_optional_parts(void)
{
    ok("2026-11-26T22:45:00", 1795733100);       /* no Z */
    ok("2026-11-26T22:45:00Z", 1795733100);      /* no fraction */
    ok("2026-11-26T22:45:00.5Z", 1795733100);    /* short fraction */
    ok("2026-11-26T22:45:00.123456Z", 1795733100); /* long fraction */
    ok("2026-11-26T22:45:00.999", 1795733100);   /* fraction, no Z */
    ok("2026-11-26 22:45:00Z", 1795733100);      /* space separator */
}

static void test_rejects(void)
{
    bad("");
    bad("2026-11-26");
    bad("2026-11-26T22:45");
    bad("2026-13-01T00:00:00Z");
    bad("2026-00-01T00:00:00Z");
    bad("2026-11-31T00:00:00Z");
    bad("2026-11-00T00:00:00Z");
    bad("2026-11-26T24:00:00Z");
    bad("2026-11-26T22:60:00Z");
    bad("2026-11-26T22:45:60Z");
    bad("2026-11-26T22:45:00.Z");
    bad("2026-11-26T22:45:00+02:00");
    bad("2026-11-26T22:45:00Zjunk");
    bad("26-11-26T22:45:00Z");
    bad("abcd-ef-ghTij:kl:mnZ");
    bad("1969-12-31T23:59:59Z");
    TEST_ASSERT_FALSE(pr_parse_iso_utc(NULL, &(ps_utc_t){0}));
    TEST_ASSERT_FALSE(pr_parse_iso_utc("2026-11-26T22:45:00Z", NULL));
}

static void test_failure_keeps_out(void)
{
    ps_utc_t t = 12345;
    TEST_ASSERT_FALSE(pr_parse_iso_utc("garbage", &t));
    TEST_ASSERT_EQUAL_INT64(12345, t);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_epoch_and_known);
    RUN_TEST(test_leap_years);
    RUN_TEST(test_year_boundary);
    RUN_TEST(test_optional_parts);
    RUN_TEST(test_rejects);
    RUN_TEST(test_failure_keeps_out);
    return UNITY_END();
}
