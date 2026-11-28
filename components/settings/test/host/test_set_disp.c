#include "unity.h"
#include "set.h"
#include "set_ram.h"
#include <string.h>

static set_ram_t ram;
static set_backend_t be;

void setUp(void) { set_ram_init(&ram, &be); }
void tearDown(void) {}

static set_ram_entry_t *entry(const char *key)
{
    for (int i = 0; i < SET_RAM_KEYS; i++) {
        if (ram.e[i].used && strcmp(ram.e[i].key, key) == 0) {
            return &ram.e[i];
        }
    }
    TEST_FAIL_MESSAGE("key not stored");
    return NULL;
}

static void test_defaults(void)
{
    set_all_t s;
    memset(&s, 0xAA, sizeof s);
    set_defaults(&s);
    TEST_ASSERT_FALSE(s.disp.night);
    TEST_ASSERT_EQUAL(22 * 60, s.disp.off_min);
    TEST_ASSERT_EQUAL(7 * 60, s.disp.on_min);
    TEST_ASSERT_TRUE(set_disp_valid(&s.disp));
    set_load(&be, &s);
    TEST_ASSERT_FALSE(s.disp.night);
    TEST_ASSERT_EQUAL(22 * 60, s.disp.off_min);
}

static void test_round_trip(void)
{
    set_disp_t d = { true, 23 * 60 + 15, 6 * 60 + 45 };
    TEST_ASSERT_EQUAL(PS_OK, set_save_disp(&be, &d));
    set_all_t s;
    TEST_ASSERT_EQUAL(PS_OK, set_load(&be, &s));
    TEST_ASSERT_TRUE(s.disp.night);
    TEST_ASSERT_EQUAL(23 * 60 + 15, s.disp.off_min);
    TEST_ASSERT_EQUAL(6 * 60 + 45, s.disp.on_min);
}

static void test_save_rejects_invalid(void)
{
    set_disp_t d = { true, 1430, 0 };
    TEST_ASSERT_EQUAL(PS_ERR_ARG, set_save_disp(&be, &d));
    d.off_min = 100; /* not a multiple of 15 */
    TEST_ASSERT_EQUAL(PS_ERR_ARG, set_save_disp(&be, &d));
    d.off_min = 0;
    d.on_min = 1440;
    TEST_ASSERT_EQUAL(PS_ERR_ARG, set_save_disp(&be, &d));
    TEST_ASSERT_EQUAL(PS_ERR_ARG, set_save_disp(&be, NULL));
    TEST_ASSERT_EQUAL(0, ram.puts);
    d.on_min = 1425;
    TEST_ASSERT_EQUAL(PS_OK, set_save_disp(&be, &d));
}

static void test_corrupt_disp_only_disp_defaults(void)
{
    set_all_t a;
    set_defaults(&a);
    strcpy(a.net.ssid, "TestNet");
    strcpy(a.net.sh_host, "shelly-1-eu.shelly.cloud");
    strcpy(a.net.sh_key, "test-key-abcdef9876");
    a.ui_page = 2;
    TEST_ASSERT_EQUAL(PS_OK, set_save_net(&be, &a.net));
    TEST_ASSERT_EQUAL(PS_OK, set_save_ui_page(&be, a.ui_page));
    set_disp_t d = { true, 21 * 60, 5 * 60 };
    TEST_ASSERT_EQUAL(PS_OK, set_save_disp(&be, &d));

    /* corrupt magic */
    entry("disp")->data[0] ^= 0xFF;
    set_all_t s;
    TEST_ASSERT_EQUAL(PS_OK, set_load(&be, &s));
    TEST_ASSERT_FALSE(s.disp.night);
    TEST_ASSERT_EQUAL(22 * 60, s.disp.off_min);
    TEST_ASSERT_EQUAL_STRING("TestNet", s.net.ssid);
    TEST_ASSERT_EQUAL(2, s.ui_page);

    /* wrong length */
    entry("disp")->data[0] ^= 0xFF;
    entry("disp")->len -= 1;
    TEST_ASSERT_EQUAL(PS_OK, set_load(&be, &s));
    TEST_ASSERT_FALSE(s.disp.night);
    entry("disp")->len += 1;

    /* invalid content (off not a multiple of 15) with a valid header */
    entry("disp")->data[8 + 2] = 7; /* off_min low byte (bool at 8, padding at 9) */
    TEST_ASSERT_EQUAL(PS_OK, set_load(&be, &s));
    TEST_ASSERT_FALSE(s.disp.night);
    TEST_ASSERT_EQUAL(22 * 60, s.disp.off_min);
}

/* Blobs written before "disp" existed (no disp key) stay readable. */
static void test_existing_blobs_unaffected(void)
{
    set_net_t n;
    memset(&n, 0, sizeof n);
    strcpy(n.ssid, "Old");
    strcpy(n.sh_host, "shelly-1-eu.shelly.cloud");
    strcpy(n.sh_key, "test-key-abcdef9876");
    TEST_ASSERT_EQUAL(PS_OK, set_save_net(&be, &n));
    TEST_ASSERT_EQUAL(PS_OK, set_save_ui_page(&be, 1));
    set_all_t s;
    TEST_ASSERT_EQUAL(PS_OK, set_load(&be, &s));
    TEST_ASSERT_EQUAL_STRING("Old", s.net.ssid);
    TEST_ASSERT_TRUE(set_net_complete(&s.net));
    TEST_ASSERT_EQUAL(1, s.ui_page);
    TEST_ASSERT_FALSE(s.disp.night);
    /* saving disp does not touch the others */
    set_disp_t d = { true, 0, 60 };
    TEST_ASSERT_EQUAL(PS_OK, set_save_disp(&be, &d));
    TEST_ASSERT_EQUAL(PS_OK, set_load(&be, &s));
    TEST_ASSERT_EQUAL_STRING("Old", s.net.ssid);
    TEST_ASSERT_EQUAL(1, s.ui_page);
    TEST_ASSERT_TRUE(s.disp.night);
}

static void test_backend_error(void)
{
    ram.fail_get = true;
    set_all_t s;
    TEST_ASSERT_EQUAL(PS_ERR_IO, set_load(&be, &s));
    TEST_ASSERT_FALSE(s.disp.night);
    ram.fail_get = false;
    ram.fail_put = true;
    set_disp_t d = { true, 0, 60 };
    TEST_ASSERT_EQUAL(PS_ERR_IO, set_save_disp(&be, &d));
}

static void test_is_night(void)
{
    set_disp_t d = { true, 22 * 60, 7 * 60 };
    TEST_ASSERT_FALSE(set_disp_is_night(&d, 21 * 60 + 59));
    TEST_ASSERT_TRUE(set_disp_is_night(&d, 22 * 60));
    TEST_ASSERT_TRUE(set_disp_is_night(&d, 23 * 60 + 59));
    TEST_ASSERT_TRUE(set_disp_is_night(&d, 0));
    TEST_ASSERT_TRUE(set_disp_is_night(&d, 3 * 60));
    TEST_ASSERT_TRUE(set_disp_is_night(&d, 6 * 60 + 59));
    TEST_ASSERT_FALSE(set_disp_is_night(&d, 7 * 60));
    TEST_ASSERT_FALSE(set_disp_is_night(&d, 12 * 60));

    set_disp_t w = { true, 1 * 60, 5 * 60 }; /* does not wrap */
    TEST_ASSERT_FALSE(set_disp_is_night(&w, 0));
    TEST_ASSERT_TRUE(set_disp_is_night(&w, 60));
    TEST_ASSERT_TRUE(set_disp_is_night(&w, 4 * 60 + 59));
    TEST_ASSERT_FALSE(set_disp_is_night(&w, 5 * 60));
    TEST_ASSERT_FALSE(set_disp_is_night(&w, 23 * 60));

    set_disp_t e = { true, 8 * 60, 8 * 60 }; /* off == on: never */
    for (int m = 0; m < 1440; m += 15) {
        TEST_ASSERT_FALSE(set_disp_is_night(&e, m));
    }

    d.night = false;
    TEST_ASSERT_FALSE(set_disp_is_night(&d, 3 * 60));
    d.night = true;
    TEST_ASSERT_FALSE(set_disp_is_night(&d, -1));
    TEST_ASSERT_FALSE(set_disp_is_night(&d, 1440));
    TEST_ASSERT_FALSE(set_disp_is_night(NULL, 0));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_defaults);
    RUN_TEST(test_round_trip);
    RUN_TEST(test_save_rejects_invalid);
    RUN_TEST(test_corrupt_disp_only_disp_defaults);
    RUN_TEST(test_existing_blobs_unaffected);
    RUN_TEST(test_backend_error);
    RUN_TEST(test_is_night);
    return UNITY_END();
}
