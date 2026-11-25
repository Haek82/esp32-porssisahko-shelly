/* Host tests for sh_parse.c (Unity). */
#include <math.h>
#include <string.h>

#include "sh.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

/* Gen3 Plug S, as returned by the v2 API ("gen" is the string "G2", online is 1). */
static const char GEN3[] =
    "[{\"id\":\"e4b063f1a2b3\",\"type\":\"SHPLG-S\",\"code\":\"S3PL-20112EU\",\"gen\":\"G2\",\"online\":1,"
    "\"status\":{\"ble\":{},\"cloud\":{\"connected\":true},"
    "\"switch:0\":{\"id\":0,\"source\":\"WS_in\",\"output\":true,\"apower\":42.5,\"voltage\":231.4,"
    "\"current\":0.201,\"aenergy\":{\"total\":1234.567,\"by_minute\":[0.0,0.0,0.0],\"minute_ts\":1764000000},"
    "\"temperature\":{\"tC\":38.2,\"tF\":100.8}},"
    "\"sys\":{\"mac\":\"E4B063F1A2B3\",\"uptime\":123456},\"wifi\":{\"sta_ip\":\"192.168.1.50\",\"rssi\":-58}},"
    "\"settings\":{\"sys\":{\"device\":{\"name\":null,\"mac\":\"E4B063F1A2B3\"}},\"switch:0\":{\"id\":0,"
    "\"name\":null,\"initial_state\":\"restore_last\"}}}]";

/* Gen3 plug with a name and the switch off, gen as number, online as bool. */
static const char GEN3_NAMED[] =
    "[{\"id\":\"e4b063f1a2b3\",\"code\":\"S3PL-20112EU\",\"gen\":3,\"online\":true,"
    "\"status\":{\"switch:0\":{\"id\":0,\"output\":false,\"apower\":0.0,\"voltage\":230.9,\"current\":0.0,"
    "\"aenergy\":{\"total\":10.0},\"temperature\":{\"tC\":30.1}}},"
    "\"settings\":{\"sys\":{\"device\":{\"name\":\"Saunaä heater\"}}}}]";

/* Gen1 Shelly Plug S: relays + meters (total in watt-minutes), tmp.tC. */
static const char GEN1[] =
    "[{\"id\":\"3494546abcde\",\"type\":\"SHPLG-S\",\"gen\":\"G1\",\"online\":1,"
    "\"status\":{\"wifi_sta\":{\"connected\":true,\"rssi\":-61},"
    "\"relays\":[{\"ison\":true,\"has_timer\":false}],"
    "\"meters\":[{\"power\":12.34,\"overpower\":0.0,\"is_valid\":true,\"timestamp\":1764000000,"
    "\"counters\":[1.0,2.0,3.0],\"total\":6000}],"
    "\"tmp\":{\"tC\":41.5,\"tF\":106.7,\"is_valid\":true}},"
    "\"settings\":{\"name\":\"Kahvinkeitin\",\"relays\":[{\"name\":null}]}}]";

/* Offline device: Shelly returns online 0 and an empty status. */
static const char OFFLINE[] =
    "[{\"id\":\"e4b063f1a2b3\",\"type\":\"SHPLG-S\",\"code\":\"S3PL-20112EU\",\"gen\":\"G2\",\"online\":0,"
    "\"status\":{},\"settings\":{}}]";

/* Two-channel device (Plus 2PM style) next to a plug. */
static const char MULTI[] =
    "[{\"id\":\"aabbccddeeff\",\"code\":\"SNSW-102P16EU\",\"gen\":\"G2\",\"online\":1,"
    "\"status\":{\"switch:0\":{\"output\":true,\"apower\":100.0,\"voltage\":230.0,\"current\":0.5,"
    "\"aenergy\":{\"total\":500.0},\"temperature\":{\"tC\":40.0}},"
    "\"switch:1\":{\"output\":false,\"apower\":0.0,\"voltage\":230.0,\"current\":0.0,"
    "\"aenergy\":{\"total\":900.5},\"temperature\":{\"tC\":41.0}}},"
    "\"settings\":{\"sys\":{\"device\":{\"name\":\"Pumppu\"}}}},"
    "{\"id\":\"e4b063f1a2b3\",\"code\":\"S3PL-20112EU\",\"gen\":\"G2\",\"online\":1,"
    "\"status\":{\"switch:0\":{\"output\":true,\"apower\":1.0}},\"settings\":{}}]";

static const char *const ID_PLUG[] = { "e4b063f1a2b3" };
static const uint8_t CH0[] = { 0 };

static void test_gen3(void)
{
    sh_status_t s[1];
    TEST_ASSERT_EQUAL(PS_OK, sh_parse_get(GEN3, strlen(GEN3), ID_PLUG, CH0, 1, s));
    TEST_ASSERT_TRUE(s[0].found);
    TEST_ASSERT_TRUE(s[0].online);
    TEST_ASSERT_TRUE(s[0].on);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 42.5f, s[0].power_w);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 231.4f, s[0].voltage_v);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.201f, s[0].current_a);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1234.567f, s[0].energy_wh);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 38.2f, s[0].temp_c);
    TEST_ASSERT_EQUAL_STRING("S3PL-20112EU", s[0].model);
    TEST_ASSERT_EQUAL_STRING("", s[0].name); /* name is null */
}

static void test_gen3_named_off_tolerant_types(void)
{
    sh_status_t s[1];
    TEST_ASSERT_EQUAL(PS_OK, sh_parse_get(GEN3_NAMED, strlen(GEN3_NAMED), ID_PLUG, CH0, 1, s));
    TEST_ASSERT_TRUE(s[0].found);
    TEST_ASSERT_TRUE(s[0].online); /* online: true */
    TEST_ASSERT_FALSE(s[0].on);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, s[0].power_w);
    TEST_ASSERT_EQUAL_STRING("Sauna\xc3\xa4 heater", s[0].name);
}

static void test_online_variants(void)
{
    const char *a = "[{\"id\":\"e4b063f1a2b3\",\"online\":\"1\",\"status\":{}}]";
    const char *b = "[{\"id\":\"e4b063f1a2b3\",\"online\":\"false\",\"status\":{}}]";
    const char *c = "[{\"id\":\"e4b063f1a2b3\",\"status\":{}}]";
    sh_status_t s[1];
    TEST_ASSERT_EQUAL(PS_OK, sh_parse_get(a, strlen(a), ID_PLUG, CH0, 1, s));
    TEST_ASSERT_TRUE(s[0].found && s[0].online);
    TEST_ASSERT_EQUAL(PS_OK, sh_parse_get(b, strlen(b), ID_PLUG, CH0, 1, s));
    TEST_ASSERT_TRUE(s[0].found);
    TEST_ASSERT_FALSE(s[0].online);
    TEST_ASSERT_EQUAL(PS_OK, sh_parse_get(c, strlen(c), ID_PLUG, CH0, 1, s));
    TEST_ASSERT_TRUE(s[0].found);
    TEST_ASSERT_FALSE(s[0].online);
}

static void test_gen1(void)
{
    const char *ids[] = { "3494546abcde" };
    sh_status_t s[1];
    TEST_ASSERT_EQUAL(PS_OK, sh_parse_get(GEN1, strlen(GEN1), ids, CH0, 1, s));
    TEST_ASSERT_TRUE(s[0].found);
    TEST_ASSERT_TRUE(s[0].online);
    TEST_ASSERT_TRUE(s[0].on);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 12.34f, s[0].power_w);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, s[0].energy_wh); /* 6000 Wmin / 60 */
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 41.5f, s[0].temp_c);
    TEST_ASSERT_TRUE(isnan(s[0].voltage_v));
    TEST_ASSERT_TRUE(isnan(s[0].current_a));
    TEST_ASSERT_EQUAL_STRING("SHPLG-S", s[0].model); /* no "code": falls back to type */
    TEST_ASSERT_EQUAL_STRING("Kahvinkeitin", s[0].name);
}

static void test_offline(void)
{
    sh_status_t s[1];
    TEST_ASSERT_EQUAL(PS_OK, sh_parse_get(OFFLINE, strlen(OFFLINE), ID_PLUG, CH0, 1, s));
    TEST_ASSERT_TRUE(s[0].found);
    TEST_ASSERT_FALSE(s[0].online);
    TEST_ASSERT_FALSE(s[0].on);
    TEST_ASSERT_TRUE(isnan(s[0].power_w));
    TEST_ASSERT_TRUE(isnan(s[0].voltage_v));
    TEST_ASSERT_TRUE(isnan(s[0].current_a));
    TEST_ASSERT_TRUE(isnan(s[0].energy_wh));
    TEST_ASSERT_TRUE(isnan(s[0].temp_c));
    TEST_ASSERT_EQUAL_STRING("S3PL-20112EU", s[0].model);
}

static void test_multi_channel(void)
{
    const char *ids[] = { "aabbccddeeff", "aabbccddeeff", "e4b063f1a2b3", "aabbccddeeff" };
    const uint8_t ch[] = { 0, 1, 0, 5 };
    sh_status_t s[4];
    TEST_ASSERT_EQUAL(PS_OK, sh_parse_get(MULTI, strlen(MULTI), ids, ch, 4, s));
    TEST_ASSERT_TRUE(s[0].found);
    TEST_ASSERT_TRUE(s[0].on);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, s[0].power_w);
    TEST_ASSERT_EQUAL_STRING("Pumppu", s[0].name);
    TEST_ASSERT_TRUE(s[1].found);
    TEST_ASSERT_FALSE(s[1].on);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 900.5f, s[1].energy_wh);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 41.0f, s[1].temp_c);
    TEST_ASSERT_TRUE(s[2].found);
    TEST_ASSERT_TRUE(s[2].on);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.0f, s[2].power_w);
    TEST_ASSERT_TRUE(isnan(s[2].voltage_v)); /* missing numbers are NAN */
    /* device exists but channel 5 does not: found, but off with NAN values */
    TEST_ASSERT_TRUE(s[3].found);
    TEST_ASSERT_FALSE(s[3].on);
    TEST_ASSERT_TRUE(isnan(s[3].power_w));
}

static void test_id_not_in_response(void)
{
    const char *ids[] = { "e4b063f1a2b3", "000000000000" };
    const uint8_t ch[] = { 0, 0 };
    sh_status_t s[2];
    TEST_ASSERT_EQUAL(PS_OK, sh_parse_get(GEN3, strlen(GEN3), ids, ch, 2, s));
    TEST_ASSERT_TRUE(s[0].found);
    TEST_ASSERT_FALSE(s[1].found);
    TEST_ASSERT_FALSE(s[1].online);
    TEST_ASSERT_TRUE(isnan(s[1].power_w));
    TEST_ASSERT_EQUAL_STRING("", s[1].model);
    /* empty array: nothing found */
    TEST_ASSERT_EQUAL(PS_OK, sh_parse_get("[]", 2, ids, ch, 2, s));
    TEST_ASSERT_FALSE(s[0].found);
    TEST_ASSERT_FALSE(s[1].found);
}

static void test_long_strings_truncated(void)
{
    char json[600];
    char longname[200];
    memset(longname, 'x', sizeof(longname) - 1);
    longname[sizeof(longname) - 1] = '\0';
    strcpy(json, "[{\"id\":\"e4b063f1a2b3\",\"code\":\"");
    strcat(json, longname);
    strcat(json, "\",\"online\":1,\"status\":{},\"settings\":{\"sys\":{\"device\":{\"name\":\"");
    strcat(json, longname);
    strcat(json, "\"}}}}]");
    sh_status_t s[1];
    TEST_ASSERT_EQUAL(PS_OK, sh_parse_get(json, strlen(json), ID_PLUG, CH0, 1, s));
    TEST_ASSERT_EQUAL(sizeof(s[0].model) - 1, strlen(s[0].model));
    TEST_ASSERT_EQUAL(sizeof(s[0].name) - 1, strlen(s[0].name));
}

static void test_utf8_truncation_not_split(void)
{
    /* 31 bytes of room: 30 'x' + 2-byte char would need 32, so the char must be dropped whole */
    char json[300] = "[{\"id\":\"e4b063f1a2b3\",\"status\":{},\"settings\":{\"name\":\"";
    for (int i = 0; i < 30; i++) {
        strcat(json, "x");
    }
    strcat(json, "\xc3\xa4\xc3\xa4\"}}]");
    sh_status_t s[1];
    TEST_ASSERT_EQUAL(PS_OK, sh_parse_get(json, strlen(json), ID_PLUG, CH0, 1, s));
    TEST_ASSERT_EQUAL(30, strlen(s[0].name));
}

static void test_garbage(void)
{
    sh_status_t s[1];
    TEST_ASSERT_EQUAL(PS_ERR_PARSE, sh_parse_get("not json", 8, ID_PLUG, CH0, 1, s));
    TEST_ASSERT_FALSE(s[0].found);
    TEST_ASSERT_EQUAL(PS_ERR_PARSE, sh_parse_get("", 0, ID_PLUG, CH0, 1, s));
    TEST_ASSERT_EQUAL(PS_ERR_PARSE, sh_parse_get("{\"a\":", 5, ID_PLUG, CH0, 1, s));
    /* an object (e.g. an error body) is not a device list */
    const char *e = "{\"error\":\"UNAUTHORIZED\"}";
    TEST_ASSERT_EQUAL(PS_ERR_PARSE, sh_parse_get(e, strlen(e), ID_PLUG, CH0, 1, s));
    /* array of junk is fine, nothing found */
    TEST_ASSERT_EQUAL(PS_OK, sh_parse_get("[1,\"a\",null,{}]", 15, ID_PLUG, CH0, 1, s));
    TEST_ASSERT_FALSE(s[0].found);
    TEST_ASSERT_EQUAL(PS_ERR_ARG, sh_parse_get(NULL, 0, ID_PLUG, CH0, 1, s));
    TEST_ASSERT_EQUAL(PS_ERR_ARG, sh_parse_get("[]", 2, NULL, CH0, 1, s));
}

static void test_len_respected(void)
{
    /* valid JSON followed by junk beyond len */
    char buf[64] = "[]garbage";
    sh_status_t s[1];
    TEST_ASSERT_EQUAL(PS_OK, sh_parse_get(buf, 2, ID_PLUG, CH0, 1, s));
}

static void test_errors(void)
{
    char buf[80];
    const char *a = "{\"error\":\"UNAUTHORIZED\",\"data\":{\"messages\":[\"Invalid authentication key\"]}}";
    TEST_ASSERT_TRUE(sh_parse_error(a, strlen(a), buf, sizeof(buf)));
    TEST_ASSERT_EQUAL_STRING("UNAUTHORIZED: Invalid authentication key", buf);

    const char *b = "{\"error\":\"DEVICE_OFFLINE\",\"data\":{\"messages\":[\"Device is offline\",\"x\"]}}";
    TEST_ASSERT_TRUE(sh_parse_error(b, strlen(b), buf, sizeof(buf)));
    TEST_ASSERT_EQUAL_STRING("DEVICE_OFFLINE: Device is offline", buf);

    const char *c = "{\"error\":\"UNAUTHORIZED\"}";
    TEST_ASSERT_TRUE(sh_parse_error(c, strlen(c), buf, sizeof(buf)));
    TEST_ASSERT_EQUAL_STRING("UNAUTHORIZED", buf);

    const char *d = "{\"error\":\"X\",\"data\":{\"messages\":[]}}";
    TEST_ASSERT_TRUE(sh_parse_error(d, strlen(d), buf, sizeof(buf)));
    TEST_ASSERT_EQUAL_STRING("X", buf);

    /* truncation to a small buffer stays terminated */
    char small[10];
    TEST_ASSERT_TRUE(sh_parse_error(a, strlen(a), small, sizeof(small)));
    TEST_ASSERT_EQUAL(9, strlen(small));
    TEST_ASSERT_EQUAL_STRING_LEN("UNAUTHORI", small, 9);

    /* not errors */
    TEST_ASSERT_FALSE(sh_parse_error(GEN3, strlen(GEN3), buf, sizeof(buf)));
    TEST_ASSERT_EQUAL_STRING("", buf);
    TEST_ASSERT_FALSE(sh_parse_error("garbage", 7, buf, sizeof(buf)));
    TEST_ASSERT_FALSE(sh_parse_error("{}", 2, buf, sizeof(buf)));
    TEST_ASSERT_FALSE(sh_parse_error("{\"error\":3}", 11, buf, sizeof(buf)));
    TEST_ASSERT_FALSE(sh_parse_error("{\"error\":\"X\"}", 13, buf, 0));
}

static void test_build_get(void)
{
    char buf[200];
    const char *ids[] = { "e4b063f1a2b3", "3494546abcde" };
    int n = sh_build_get_body(buf, sizeof(buf), ids, 2);
    const char *want = "{\"ids\":[\"e4b063f1a2b3\",\"3494546abcde\"],\"select\":[\"status\",\"settings\"]}";
    TEST_ASSERT_EQUAL((int)strlen(want), n);
    TEST_ASSERT_EQUAL_STRING(want, buf);

    /* exact fit works, one byte less fails */
    char exact[256];
    n = sh_build_get_body(exact, strlen(want) + 1, ids, 2);
    TEST_ASSERT_EQUAL((int)strlen(want), n);
    TEST_ASSERT_EQUAL(-1, sh_build_get_body(exact, strlen(want), ids, 2));
    TEST_ASSERT_EQUAL(-1, sh_build_get_body(exact, 1, ids, 2));
    TEST_ASSERT_EQUAL(-1, sh_build_get_body(exact, 0, ids, 2));

    /* bad input */
    TEST_ASSERT_EQUAL(-1, sh_build_get_body(buf, sizeof(buf), ids, 0));
    TEST_ASSERT_EQUAL(-1, sh_build_get_body(NULL, sizeof(buf), ids, 2));
    const char *with_null[] = { "e4b063f1a2b3", NULL };
    TEST_ASSERT_EQUAL(-1, sh_build_get_body(buf, sizeof(buf), with_null, 2));
}

static void test_build_escaping(void)
{
    char buf[200];
    const char *ids[] = { "a\"b\\c\n\x01" };
    int n = sh_build_get_body(buf, sizeof(buf), ids, 1);
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_EQUAL_STRING("{\"ids\":[\"a\\\"b\\\\c\\n\\u0001\"],\"select\":[\"status\",\"settings\"]}", buf);

    n = sh_build_set_body(buf, sizeof(buf), "x\"y", 1, true);
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_EQUAL_STRING("{\"id\":\"x\\\"y\",\"channel\":1,\"on\":true}", buf);
}

static void test_build_set(void)
{
    char buf[100];
    int n = sh_build_set_body(buf, sizeof(buf), "e4b063f1a2b3", 0, false);
    const char *want = "{\"id\":\"e4b063f1a2b3\",\"channel\":0,\"on\":false}";
    TEST_ASSERT_EQUAL((int)strlen(want), n);
    TEST_ASSERT_EQUAL_STRING(want, buf);
    n = sh_build_set_body(buf, sizeof(buf), "e4b063f1a2b3", 255, true);
    TEST_ASSERT_EQUAL_STRING("{\"id\":\"e4b063f1a2b3\",\"channel\":255,\"on\":true}", buf);

    char tiny[20];
    TEST_ASSERT_EQUAL(-1, sh_build_set_body(tiny, sizeof(tiny), "e4b063f1a2b3", 0, true));
    TEST_ASSERT_EQUAL(-1, sh_build_set_body(buf, sizeof(buf), NULL, 0, true));
    TEST_ASSERT_EQUAL(-1, sh_build_set_body(buf, sizeof(buf), "", 0, true));
    TEST_ASSERT_EQUAL(-1, sh_build_set_body(buf, 0, "e4b063f1a2b3", 0, true));
    /* round trip: the body is valid JSON that sh_parse_error does not treat as an error */
    TEST_ASSERT_FALSE(sh_parse_error(buf, strlen(buf), tiny, sizeof(tiny)));
}

static void expect_host(const char *in, const char *want)
{
    char out[SH_HOST_LEN];
    memset(out, 'Z', sizeof(out));
    bool ok = sh_normalize_host(in, out, sizeof(out));
    if (want) {
        TEST_ASSERT_TRUE_MESSAGE(ok, in);
        TEST_ASSERT_EQUAL_STRING(want, out);
    } else {
        TEST_ASSERT_FALSE_MESSAGE(ok, in);
        TEST_ASSERT_EQUAL_STRING("", out);
    }
}

static void test_normalize_host(void)
{
    expect_host(" https://shelly-310-eu.shelly.cloud/ ", "shelly-310-eu.shelly.cloud");
    expect_host("http://Shelly-310-EU.shelly.cloud", "shelly-310-eu.shelly.cloud");
    expect_host("HTTPS://shelly-310-eu.shelly.cloud/v2/devices?x=1", "shelly-310-eu.shelly.cloud");
    expect_host("shelly-310-eu.shelly.cloud///", "shelly-310-eu.shelly.cloud");
    expect_host("\tshelly-1-eu.shelly.cloud\r\n", "shelly-1-eu.shelly.cloud");
    expect_host("a.b", "a.b");

    expect_host("", NULL);
    expect_host("   ", NULL);
    expect_host("https://", NULL);
    expect_host("localhost", NULL);                    /* no dot */
    expect_host("shelly cloud.com", NULL);             /* space inside */
    expect_host("shelly_1.cloud", NULL);               /* underscore */
    expect_host("sh\xc3\xa4lly.cloud", NULL);          /* non-ascii */
    expect_host("host.cloud:8080", NULL);              /* port not allowed */
    expect_host("user@host.cloud", NULL);
    expect_host(".cloud.com", NULL);
    expect_host("cloud.com.", NULL);
    expect_host("a..b", NULL);
    expect_host("ftp://host.cloud", NULL);             /* ':' rejected */
    expect_host("/path.only", NULL);

    /* length: 95 chars ok, 96 not */
    char longhost[200];
    memset(longhost, 'a', sizeof(longhost));
    longhost[1] = '.';
    longhost[95] = '\0';
    char out[SH_HOST_LEN];
    TEST_ASSERT_TRUE(sh_normalize_host(longhost, out, sizeof(out)));
    TEST_ASSERT_EQUAL(95, strlen(out));
    longhost[95] = 'a';
    longhost[96] = '\0';
    TEST_ASSERT_FALSE(sh_normalize_host(longhost, out, sizeof(out)));

    /* small output buffer */
    char small[8];
    TEST_ASSERT_FALSE(sh_normalize_host("shelly.cloud", small, sizeof(small)));
    TEST_ASSERT_TRUE(sh_normalize_host("a.cloud", small, 8));
    TEST_ASSERT_FALSE(sh_normalize_host("a.cloud", small, 7));
    TEST_ASSERT_FALSE(sh_normalize_host("a.cloud", small, 0));
    TEST_ASSERT_FALSE(sh_normalize_host(NULL, small, sizeof(small)));
    TEST_ASSERT_FALSE(sh_normalize_host("a.cloud", NULL, 8));
}

static void test_id_valid(void)
{
    TEST_ASSERT_TRUE(sh_id_valid("e4b063f1a2b3"));
    TEST_ASSERT_TRUE(sh_id_valid("ABCdef_-0123"));
    TEST_ASSERT_TRUE(sh_id_valid("abcdef"));                   /* 6 */
    TEST_ASSERT_FALSE(sh_id_valid("abcde"));                   /* 5 */
    TEST_ASSERT_TRUE(sh_id_valid("abcdefghijklmnopqrstuvw"));  /* 23 */
    TEST_ASSERT_FALSE(sh_id_valid("abcdefghijklmnopqrstuvwx")); /* 24 */
    TEST_ASSERT_FALSE(sh_id_valid(""));
    TEST_ASSERT_FALSE(sh_id_valid(NULL));
    TEST_ASSERT_FALSE(sh_id_valid("abc def123"));
    TEST_ASSERT_FALSE(sh_id_valid("abc\"def123"));
    TEST_ASSERT_FALSE(sh_id_valid("abc\xc3\xa4" "def"));
    TEST_ASSERT_FALSE(sh_id_valid("abc.def123"));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_gen3);
    RUN_TEST(test_gen3_named_off_tolerant_types);
    RUN_TEST(test_online_variants);
    RUN_TEST(test_gen1);
    RUN_TEST(test_offline);
    RUN_TEST(test_multi_channel);
    RUN_TEST(test_id_not_in_response);
    RUN_TEST(test_long_strings_truncated);
    RUN_TEST(test_utf8_truncation_not_split);
    RUN_TEST(test_garbage);
    RUN_TEST(test_len_respected);
    RUN_TEST(test_errors);
    RUN_TEST(test_build_get);
    RUN_TEST(test_build_escaping);
    RUN_TEST(test_build_set);
    RUN_TEST(test_normalize_host);
    RUN_TEST(test_id_valid);
    return UNITY_END();
}
