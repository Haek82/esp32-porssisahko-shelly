#include "unity.h"
#include "set.h"
#include "set_ram.h"
#include <math.h>
#include <string.h>

static set_ram_t ram;
static set_backend_t be;

void setUp(void) { set_ram_init(&ram, &be); }
void tearDown(void) {}

#define PASS_FAKE "test-pass-1234"
#define KEY_FAKE  "test-key-abcdef9876"
#define HDR       8 /* blob header: magic u32, version u16, size u16 */

typedef struct { uint8_t count; set_plug_t plug[PS_MAX_PLUGS]; } plugs_raw_t;

static void fill_plug(set_plug_t *p, const char *name, const char *id)
{
    set_plug_defaults(p, 0);
    strcpy(p->name, name);
    strcpy(p->id, id);
}

static set_all_t sample(void)
{
    set_all_t s;
    set_defaults(&s);
    strcpy(s.net.ssid, "TestNet");
    strcpy(s.net.pass, PASS_FAKE);
    strcpy(s.net.sh_host, "shelly-1-eu.shelly.cloud");
    strcpy(s.net.sh_key, KEY_FAKE);
    s.plug_count = 2;
    fill_plug(&s.plug[0], "Boiler", "aabbccddeeff");
    fill_plug(&s.plug[1], "Sauna", "112233445566");
    s.plug[1].mode = CTL_MODE_MANUAL;
    s.plug[1].thr.on_below = -1.5f;
    s.plug[1].thr.off_above = 7.25f;
    s.plug[1].channel = 1;
    s.ui_page = 2;
    return s;
}

static void save_all(const set_all_t *a)
{
    TEST_ASSERT_EQUAL(PS_OK, set_save_net(&be, &a->net));
    TEST_ASSERT_EQUAL(PS_OK, set_save_plugs(&be, a));
    TEST_ASSERT_EQUAL(PS_OK, set_save_ui_page(&be, a->ui_page));
}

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
    TEST_ASSERT_EQUAL(0, s.plug_count);
    TEST_ASSERT_EQUAL(0, s.ui_page);
    TEST_ASSERT_EQUAL_STRING("", s.net.ssid);
    TEST_ASSERT_FALSE(set_net_complete(&s.net));
    TEST_ASSERT_EQUAL_STRING("Pistorasia 1", s.plug[0].name);
    TEST_ASSERT_EQUAL_STRING("Pistorasia 4", s.plug[3].name);
    TEST_ASSERT_EQUAL_FLOAT(10.0f, s.plug[0].thr.on_below);
    TEST_ASSERT_EQUAL_FLOAT(20.0f, s.plug[0].thr.off_above);
    TEST_ASSERT_EQUAL(CTL_MODE_AUTO, s.plug[0].mode);
}

static void test_load_empty_backend(void)
{
    set_all_t s;
    TEST_ASSERT_EQUAL(PS_OK, set_load(&be, &s));
    TEST_ASSERT_EQUAL(0, s.plug_count);
    TEST_ASSERT_FALSE(set_net_complete(&s.net));
}

static void test_net_complete_and_plug_valid(void)
{
    set_all_t s = sample();
    TEST_ASSERT_TRUE(set_net_complete(&s.net));
    s.net.sh_key[0] = 0;
    TEST_ASSERT_FALSE(set_net_complete(&s.net));
    TEST_ASSERT_TRUE(set_plug_valid(&s.plug[0]));
    set_plug_t p = s.plug[0];
    p.name[0] = 0;
    TEST_ASSERT_FALSE(set_plug_valid(&p));
    p = s.plug[0];
    strcpy(p.id, "ab");
    TEST_ASSERT_FALSE(set_plug_valid(&p));
    p = s.plug[0];
    strcpy(p.id, "abc def ghi");
    TEST_ASSERT_FALSE(set_plug_valid(&p));
    p = s.plug[0];
    p.thr.on_below = 30;
    TEST_ASSERT_FALSE(set_plug_valid(&p));
    p = s.plug[0];
    p.thr.off_above = NAN;
    TEST_ASSERT_FALSE(set_plug_valid(&p));
    p = s.plug[0];
    p.mode = (ctl_mode_t)7;
    TEST_ASSERT_FALSE(set_plug_valid(&p));
    p = s.plug[0];
    memset(p.name, 'x', sizeof p.name); /* unterminated */
    TEST_ASSERT_FALSE(set_plug_valid(&p));
}

static void test_round_trip(void)
{
    set_all_t a = sample(), b;
    save_all(&a);
    TEST_ASSERT_EQUAL(PS_OK, set_load(&be, &b));
    TEST_ASSERT_EQUAL_STRING(a.net.ssid, b.net.ssid);
    TEST_ASSERT_EQUAL_STRING(a.net.pass, b.net.pass);
    TEST_ASSERT_EQUAL_STRING(a.net.sh_host, b.net.sh_host);
    TEST_ASSERT_EQUAL_STRING(a.net.sh_key, b.net.sh_key);
    TEST_ASSERT_EQUAL(2, b.plug_count);
    TEST_ASSERT_EQUAL_STRING("Boiler", b.plug[0].name);
    TEST_ASSERT_EQUAL_STRING("112233445566", b.plug[1].id);
    TEST_ASSERT_EQUAL(1, b.plug[1].channel);
    TEST_ASSERT_EQUAL(CTL_MODE_MANUAL, b.plug[1].mode);
    TEST_ASSERT_EQUAL_FLOAT(-1.5f, b.plug[1].thr.on_below);
    TEST_ASSERT_EQUAL_FLOAT(7.25f, b.plug[1].thr.off_above);
    TEST_ASSERT_EQUAL(2, b.ui_page);
}

static void test_partial_keys(void)
{
    set_all_t a = sample(), b;
    TEST_ASSERT_EQUAL(PS_OK, set_save_net(&be, &a.net));
    TEST_ASSERT_EQUAL(PS_OK, set_load(&be, &b));
    TEST_ASSERT_TRUE(set_net_complete(&b.net));
    TEST_ASSERT_EQUAL(0, b.plug_count);
    TEST_ASSERT_EQUAL(0, b.ui_page);

    set_ram_init(&ram, &be);
    TEST_ASSERT_EQUAL(PS_OK, set_save_ui_page(&be, 1));
    TEST_ASSERT_EQUAL(PS_OK, set_load(&be, &b));
    TEST_ASSERT_FALSE(set_net_complete(&b.net));
    TEST_ASSERT_EQUAL(1, b.ui_page);
}

typedef void (*mut_fn)(set_ram_entry_t *e);

/* corrupt one blob, check that only that part falls back to defaults */
static void corrupt_and_check(const char *key, mut_fn mut, bool net_bad, bool plugs_bad, bool ui_bad)
{
    set_ram_init(&ram, &be);
    set_all_t a = sample(), b;
    save_all(&a);
    mut(entry(key));
    TEST_ASSERT_EQUAL(PS_OK, set_load(&be, &b));
    TEST_ASSERT_EQUAL(!net_bad, set_net_complete(&b.net));
    TEST_ASSERT_EQUAL(plugs_bad ? 0 : 2, b.plug_count);
    TEST_ASSERT_EQUAL(ui_bad ? 0 : 2, b.ui_page);
    if (net_bad) {
        TEST_ASSERT_EQUAL_STRING("", b.net.ssid);
        TEST_ASSERT_EQUAL_STRING("", b.net.pass);
        TEST_ASSERT_EQUAL_STRING("", b.net.sh_key);
    }
}

static void m_magic(set_ram_entry_t *e) { e->data[0] ^= 0xFF; }
static void m_version(set_ram_entry_t *e) { e->data[4] = 99; }
static void m_hsize(set_ram_entry_t *e) { e->data[6] ^= 1; }
static void m_len(set_ram_entry_t *e) { e->len -= 1; }
static void m_longer(set_ram_entry_t *e) { e->data[e->len] = 0; e->len += 1; }
static void m_empty(set_ram_entry_t *e) { e->len = 0; }
static void m_net_unterminated(set_ram_entry_t *e) { memset(e->data + HDR, 'A', 33); } /* whole ssid */

static void test_corrupt_header(void)
{
    const char *keys[3] = { "net", "plugs", "ui" };
    mut_fn muts[] = { m_magic, m_version, m_hsize, m_len, m_longer, m_empty };
    for (int k = 0; k < 3; k++) {
        for (unsigned m = 0; m < sizeof muts / sizeof *muts; m++) {
            corrupt_and_check(keys[k], muts[m], k == 0, k == 1, k == 2);
        }
    }
}

static void test_net_unterminated(void)
{
    corrupt_and_check("net", m_net_unterminated, true, false, false);
}

static void edit_plugs(void (*f)(plugs_raw_t *))
{
    set_ram_entry_t *e = entry("plugs");
    plugs_raw_t r;
    TEST_ASSERT_EQUAL(HDR + sizeof r, e->len);
    memcpy(&r, e->data + HDR, sizeof r);
    f(&r);
    memcpy(e->data + HDR, &r, sizeof r);
}

static void f_nan(plugs_raw_t *r) { r->plug[1].thr.on_below = NAN; }
static void f_inf(plugs_raw_t *r) { r->plug[0].thr.off_above = INFINITY; }
static void f_order(plugs_raw_t *r) { r->plug[0].thr.on_below = 25; }
static void f_mode(plugs_raw_t *r) { r->plug[0].mode = (ctl_mode_t)5; }
static void f_count9(plugs_raw_t *r) { r->count = 9; }
static void f_name(plugs_raw_t *r) { memset(r->plug[0].name, 'n', sizeof r->plug[0].name); }
static void f_id(plugs_raw_t *r) { strcpy(r->plug[0].id, "x"); }
static void f_unused_bad(plugs_raw_t *r) { r->plug[3].thr.on_below = NAN; }

static void check_plugs_defaulted(void (*f)(plugs_raw_t *), bool expect_defaulted)
{
    set_ram_init(&ram, &be);
    set_all_t a = sample(), b;
    save_all(&a);
    edit_plugs(f);
    TEST_ASSERT_EQUAL(PS_OK, set_load(&be, &b));
    TEST_ASSERT_EQUAL(expect_defaulted ? 0 : 2, b.plug_count);
    if (expect_defaulted) {
        TEST_ASSERT_EQUAL_FLOAT(10.0f, b.plug[0].thr.on_below);
        TEST_ASSERT_EQUAL_STRING("Pistorasia 1", b.plug[0].name);
    }
    TEST_ASSERT_TRUE(set_net_complete(&b.net)); /* other parts untouched */
    TEST_ASSERT_EQUAL(2, b.ui_page);
}

static void test_corrupt_plugs_content(void)
{
    check_plugs_defaulted(f_nan, true);
    check_plugs_defaulted(f_inf, true);
    check_plugs_defaulted(f_order, true);
    check_plugs_defaulted(f_mode, true);
    check_plugs_defaulted(f_count9, true);
    check_plugs_defaulted(f_name, true);
    check_plugs_defaulted(f_id, true);
    check_plugs_defaulted(f_unused_bad, false); /* garbage beyond plug_count is ignored */
}

static void test_save_plugs_rejects_invalid(void)
{
    set_all_t a = sample();
    a.plug_count = 5;
    TEST_ASSERT_EQUAL(PS_ERR_ARG, set_save_plugs(&be, &a));
    a.plug_count = 2;
    strcpy(a.plug[1].id, "x");
    TEST_ASSERT_EQUAL(PS_ERR_ARG, set_save_plugs(&be, &a));
    TEST_ASSERT_EQUAL(0, ram.puts);
}

static void test_save_plug_control(void)
{
    set_all_t a = sample(), b;
    save_all(&a);
    ctl_thr_t t = { 3.5f, 12.0f };
    TEST_ASSERT_EQUAL(PS_OK, set_save_plug_control(&be, 0, CTL_MODE_MANUAL, &t));
    TEST_ASSERT_EQUAL(PS_OK, set_load(&be, &b));
    TEST_ASSERT_EQUAL(CTL_MODE_MANUAL, b.plug[0].mode);
    TEST_ASSERT_EQUAL_FLOAT(3.5f, b.plug[0].thr.on_below);
    TEST_ASSERT_EQUAL_FLOAT(12.0f, b.plug[0].thr.off_above);
    TEST_ASSERT_EQUAL_STRING("Boiler", b.plug[0].name);
    TEST_ASSERT_EQUAL_STRING("Sauna", b.plug[1].name);
    TEST_ASSERT_EQUAL_FLOAT(-1.5f, b.plug[1].thr.on_below); /* untouched */
    TEST_ASSERT_TRUE(set_net_complete(&b.net));

    TEST_ASSERT_EQUAL(PS_ERR_ARG, set_save_plug_control(&be, 2, CTL_MODE_AUTO, &t));
    TEST_ASSERT_EQUAL(PS_ERR_ARG, set_save_plug_control(&be, -1, CTL_MODE_AUTO, &t));
    ctl_thr_t bad = { 20.0f, 10.0f };
    TEST_ASSERT_EQUAL(PS_ERR_ARG, set_save_plug_control(&be, 0, CTL_MODE_AUTO, &bad));
    bad.on_below = NAN;
    TEST_ASSERT_EQUAL(PS_ERR_ARG, set_save_plug_control(&be, 0, CTL_MODE_AUTO, &bad));
    TEST_ASSERT_EQUAL(PS_ERR_ARG, set_save_plug_control(&be, 0, (ctl_mode_t)9, &t));
    TEST_ASSERT_EQUAL(PS_OK, set_load(&be, &b));
    TEST_ASSERT_EQUAL_FLOAT(3.5f, b.plug[0].thr.on_below); /* failures changed nothing */

    set_ram_init(&ram, &be); /* nothing stored */
    TEST_ASSERT_EQUAL(PS_ERR_ARG, set_save_plug_control(&be, 0, CTL_MODE_AUTO, &t));
}

static void test_factory_reset(void)
{
    set_all_t a = sample(), b;
    save_all(&a);
    TEST_ASSERT_EQUAL(PS_OK, set_factory_reset(&be));
    TEST_ASSERT_EQUAL(PS_OK, set_load(&be, &b));
    TEST_ASSERT_FALSE(set_net_complete(&b.net));
    TEST_ASSERT_EQUAL(0, b.plug_count);
    TEST_ASSERT_EQUAL(0, b.ui_page);
    TEST_ASSERT_EQUAL_STRING("", b.net.pass);
    TEST_ASSERT_EQUAL_STRING("", b.net.sh_key);
    for (int i = 0; i < SET_RAM_KEYS; i++) {
        TEST_ASSERT_FALSE(ram.e[i].used);
    }
}

static void test_backend_errors(void)
{
    set_all_t a = sample(), b;
    ram.fail_put = true;
    TEST_ASSERT_EQUAL(PS_ERR_IO, set_save_net(&be, &a.net));
    TEST_ASSERT_EQUAL(PS_ERR_IO, set_save_ui_page(&be, 1));
    ram.fail_put = false;
    set_save_net(&be, &a.net);
    ram.fail_get = true;
    TEST_ASSERT_EQUAL(PS_ERR_IO, set_load(&be, &b));
    TEST_ASSERT_FALSE(set_net_complete(&b.net)); /* defaults on IO failure */
    TEST_ASSERT_EQUAL(PS_ERR_ARG, set_load(NULL, &b));
    TEST_ASSERT_EQUAL(PS_ERR_ARG, set_save_net(&be, NULL));
}

#define BUL "\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2"

static void test_mask(void)
{
    char out[32];
    set_mask_secret("", out, sizeof out);
    TEST_ASSERT_EQUAL_STRING("", out);
    set_mask_secret(NULL, out, sizeof out);
    TEST_ASSERT_EQUAL_STRING("", out);
    set_mask_secret("abcde", out, sizeof out);
    TEST_ASSERT_EQUAL_STRING(BUL, out);
    set_mask_secret("a", out, sizeof out);
    TEST_ASSERT_EQUAL_STRING(BUL, out);
    set_mask_secret("abcdef", out, sizeof out);
    TEST_ASSERT_EQUAL_STRING(BUL "cdef", out);
    TEST_ASSERT_EQUAL(16, strlen(out));
    set_mask_secret("0123456789abcdef3f9c", out, sizeof out);
    TEST_ASSERT_EQUAL_STRING(BUL "3f9c", out);
    TEST_ASSERT_EQUAL_HEX8(0xE2, (uint8_t)out[0]); /* U+2022 */
    TEST_ASSERT_EQUAL_HEX8(0x80, (uint8_t)out[1]);
    TEST_ASSERT_EQUAL_HEX8(0xA2, (uint8_t)out[2]);
    set_mask_secret(KEY_FAKE, out, sizeof out);
    TEST_ASSERT_NULL(strstr(out, "test-key"));
    TEST_ASSERT_NOT_NULL(strstr(out, "9876"));
    /* small buffers: no overflow, no cut bullet */
    char small[14];
    memset(small, 'Z', sizeof small);
    set_mask_secret("0123456789", small, sizeof small);
    TEST_ASSERT_EQUAL(13, strlen(small));
    char s2[8];
    set_mask_secret("0123456789", s2, sizeof s2);
    TEST_ASSERT_EQUAL_STRING("\xE2\x80\xA2\xE2\x80\xA2", s2);
    char s1[1] = { 'Z' };
    set_mask_secret("0123456789", s1, 1);
    TEST_ASSERT_EQUAL('\0', s1[0]);
    /* tail that would start inside a UTF-8 sequence */
    set_mask_secret("abcde\xE2\x82\xAC\xE2\x82\xAC", out, sizeof out);
    TEST_ASSERT_EQUAL_STRING(BUL "\xE2\x82\xAC", out);
}

/* The only API that turns a secret into something displayable is set_mask_secret. */
static void test_no_public_secret_path(void)
{
    set_all_t a = sample(), b;
    save_all(&a);
    char out[32];
    set_mask_secret(a.net.sh_key, out, sizeof out);
    TEST_ASSERT_NULL(strstr(out, "test-key-abc"));
    set_mask_secret(a.net.pass, out, sizeof out);
    TEST_ASSERT_NULL(strstr(out, "test-pass"));
    /* defaults never contain secrets, also after a corrupt net blob */
    entry("net")->data[0] ^= 0xFF;
    TEST_ASSERT_EQUAL(PS_OK, set_load(&be, &b));
    TEST_ASSERT_EQUAL_STRING("", b.net.pass);
    TEST_ASSERT_EQUAL_STRING("", b.net.sh_key);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_defaults);
    RUN_TEST(test_load_empty_backend);
    RUN_TEST(test_net_complete_and_plug_valid);
    RUN_TEST(test_round_trip);
    RUN_TEST(test_partial_keys);
    RUN_TEST(test_corrupt_header);
    RUN_TEST(test_net_unterminated);
    RUN_TEST(test_corrupt_plugs_content);
    RUN_TEST(test_save_plugs_rejects_invalid);
    RUN_TEST(test_save_plug_control);
    RUN_TEST(test_factory_reset);
    RUN_TEST(test_backend_errors);
    RUN_TEST(test_mask);
    RUN_TEST(test_no_public_secret_path);
    return UNITY_END();
}
