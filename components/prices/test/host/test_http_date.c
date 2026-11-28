/* pr_parse_http_date: RFC 7231 IMF-fixdate ("Sat, 28 Nov 2026 19:43:12 GMT"). */
#include <stdio.h>

#include "pr.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static void ok(const char *s, ps_utc_t want)
{
    ps_utc_t t = -1;
    TEST_ASSERT_TRUE_MESSAGE(pr_parse_http_date(s, &t), s);
    TEST_ASSERT_EQUAL_INT64_MESSAGE(want, t, s);
}

static void bad(const char *s)
{
    ps_utc_t t = 12345;
    TEST_ASSERT_FALSE_MESSAGE(pr_parse_http_date(s, &t), s);
    TEST_ASSERT_EQUAL_INT64_MESSAGE(12345, t, s);   /* untouched on failure */
}

static void test_valid(void)
{
    ok("Sat, 28 Nov 2026 19:43:12 GMT", 1795894992);
    ok("Sun, 06 Nov 1994 08:49:37 GMT", 784111777);   /* the RFC's own example */
    ok("Thu, 01 Jan 1970 00:00:00 GMT", 0);
    ok("Tue, 29 Feb 2028 12:00:00 GMT", 1835438400);  /* leap day */
    ok("Mon, 30 Mar 2026 00:59:59 GMT", 1774832399);  /* day after the EU DST change: GMT stays GMT */
    ok("Wed, 31 Dec 2025 23:59:59 GMT", 1767225599);
}

static void test_all_weekdays_and_months(void)
{
    /* every month name (first of each month 2026), which also covers every weekday name */
    ok("Thu, 01 Jan 2026 00:00:00 GMT", 1767225600);
    ok("Sun, 01 Feb 2026 00:00:00 GMT", 1769904000);
    ok("Sun, 01 Mar 2026 00:00:00 GMT", 1772323200);
    ok("Wed, 01 Apr 2026 00:00:00 GMT", 1775001600);
    ok("Fri, 01 May 2026 00:00:00 GMT", 1777593600);
    ok("Mon, 01 Jun 2026 00:00:00 GMT", 1780272000);
    ok("Wed, 01 Jul 2026 00:00:00 GMT", 1782864000);
    ok("Sat, 01 Aug 2026 00:00:00 GMT", 1785542400);
    ok("Tue, 01 Sep 2026 00:00:00 GMT", 1788220800);
    ok("Thu, 01 Oct 2026 00:00:00 GMT", 1790812800);
    ok("Sun, 01 Nov 2026 00:00:00 GMT", 1793491200);
    ok("Tue, 01 Dec 2026 00:00:00 GMT", 1796083200);
    ok("Fri, 15 May 2026 06:30:00 GMT", 1778826600);
}

static void test_invalid(void)
{
    bad(NULL);
    bad("");
    bad("Sat, 28 Nov 2026 19:43:12");              /* no zone */
    bad("Sat, 28 Nov 2026 19:43:12 UTC");          /* only GMT is IMF-fixdate */
    bad("Sat, 28 Nov 2026 19:43:12 GMT ");         /* trailing junk */
    bad("Sat, 28 Nov 2026 19:43:12 +0000");
    bad("Fri, 28 Nov 2026 19:43:12 GMT");          /* weekday does not match the date */
    bad("Sun, 28 Nov 2026 19:43:12 GMT");
    bad("Sat 28 Nov 2026 19:43:12 GMT");           /* no comma */
    bad("Sat, 8 Nov 2026 19:43:12 GMT");           /* one-digit day */
    bad("Saturday, 28-Nov-26 19:43:12 GMT");       /* obsolete RFC 850 form */
    bad("Sat Nov 28 19:43:12 2026");               /* obsolete asctime form */
    bad("sat, 28 nov 2026 19:43:12 GMT");          /* names are case-sensitive */
    bad("Sat, 28 Noe 2026 19:43:12 GMT");          /* unknown month */
    bad("Sab, 28 Nov 2026 19:43:12 GMT");          /* unknown weekday */
    bad("Sat, 28 Nov 26 19:43:12 GMT");            /* two-digit year */
    bad("Mon, 29 Feb 2027 12:00:00 GMT");          /* not a leap year */
    bad("Sun, 31 Apr 2026 12:00:00 GMT");          /* April has 30 days */
    bad("Sat, 00 Nov 2026 19:43:12 GMT");
    bad("Sat, 28 Nov 2026 24:00:00 GMT");
    bad("Sat, 28 Nov 2026 19:60:00 GMT");
    bad("Sat, 28 Nov 2026 19:43:60 GMT");          /* leap seconds are not accepted */
    bad("Wed, 31 Dec 1969 23:59:59 GMT");          /* before 1970 */
    bad("Sat, 28 Nov 2026 19:43");                 /* cut off */
    bad("Sat,");
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_valid);
    RUN_TEST(test_all_weekdays_and_months);
    RUN_TEST(test_invalid);
    return UNITY_END();
}
