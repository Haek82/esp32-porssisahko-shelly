/* ps_json_nesting_ok: bracket/brace depth pre-check before cJSON. */
#include <stdio.h>
#include <string.h>

#include "ps_json.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static bool ok(const char *s, int max) { return ps_json_nesting_ok(s, strlen(s), max); }

static void test_flat_and_empty(void)
{
    TEST_ASSERT_TRUE(ok("", 0));
    TEST_ASSERT_TRUE(ps_json_nesting_ok(NULL, 0, 0));
    TEST_ASSERT_TRUE(ok("{\"a\":1}", 1));
    TEST_ASSERT_FALSE(ok("{\"a\":1}", 0));
    TEST_ASSERT_TRUE(ok("{\"plugs\":[{\"name\":\"x\",\"id\":\"abc123\"}]}", 3));
    TEST_ASSERT_FALSE(ok("{\"plugs\":[{\"name\":\"x\",\"id\":\"abc123\"}]}", 2));
}

static void test_siblings_do_not_add_up(void)
{
    TEST_ASSERT_TRUE(ok("[[],[],[],{},{}]", 2));
    TEST_ASSERT_TRUE(ok("{\"a\":[1],\"b\":[2],\"c\":{\"d\":[3]}}", 3));
}

static void test_deep_rejected(void)
{
    char buf[700];
    memset(buf, '[', 300);
    memset(buf + 300, ']', 300);
    buf[600] = 0;
    TEST_ASSERT_FALSE(ok(buf, 16));
    TEST_ASSERT_TRUE(ok(buf, 300));
    /* exactly at the limit */
    char b16[40];
    memset(b16, '{', 16);
    b16[16] = 0;
    TEST_ASSERT_TRUE(ok(b16, 16));
    TEST_ASSERT_FALSE(ok(b16, 15));
}

static void test_brackets_in_strings_ignored(void)
{
    TEST_ASSERT_TRUE(ok("{\"name\":\"[[[[[[[[{{{{\"}", 1));
    /* escaped quote does not end the string */
    TEST_ASSERT_TRUE(ok("{\"n\":\"a\\\"[[[[\"}", 1));
    /* escaped backslash before the closing quote: the string ends, the next '[' counts */
    TEST_ASSERT_FALSE(ok("{\"n\":\"a\\\\\",\"m\":[1]}", 1));
    TEST_ASSERT_TRUE(ok("{\"n\":\"a\\\\\",\"m\":[1]}", 2));
    /* only the length given is scanned */
    TEST_ASSERT_TRUE(ps_json_nesting_ok("{[[[", 1, 1));
}

static void test_stray_closers(void)
{
    TEST_ASSERT_TRUE(ok("]]]}}}[", 1));
    TEST_ASSERT_FALSE(ok("]]]}}}[[", 1));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_flat_and_empty);
    RUN_TEST(test_siblings_do_not_add_up);
    RUN_TEST(test_deep_rejected);
    RUN_TEST(test_brackets_in_strings_ignored);
    RUN_TEST(test_stray_closers);
    return UNITY_END();
}
