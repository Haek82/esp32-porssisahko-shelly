/* Demo data for the UI (T7): implements the app.h interface locally with the example prices of
 * docs/ui-mockup.html, so the UI can be built and seen without network or the app task (T9).
 * Compiled only with -DUI_DEMO_DATA; T9 leaves it undefined and provides app.c instead.
 *
 * Options (compile definitions):
 *   UI_DEMO_PLUGS     1..4   number of demo plugs (default 1)
 *   UI_DEMO_SCENARIO  0 normal, 1 setup mode, 2 start-up screen (no time yet), 3 plug 1 offline
 *   UI_DEMO_SPEED     clock speed factor (default 1; 60 = one demo minute per second)
 */
#ifdef UI_DEMO_DATA

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"

#include "app.h"

#ifndef UI_DEMO_PLUGS
#define UI_DEMO_PLUGS 1
#endif
#ifndef UI_DEMO_SCENARIO
#define UI_DEMO_SCENARIO 0
#endif
#ifndef UI_DEMO_SPEED
#define UI_DEMO_SPEED 1
#endif

static const char *TAG = "ui_demo";

/* c/kWh incl. VAT, 15-min slots from 2026-11-24T22:00:00Z (= 25.11. 00:00 Finnish time), 2 days */
static const float k_prices[192] = {
    14.26f, 14.26f, 14.26f, 14.26f, 14.26f, 18.83f, 18.48f, 17.3f, 18.83f, 17.32f, 14.85f, 13.7f,
    17.76f, 15.14f, 15.14f, 14.07f, 17.49f, 17.57f, 15.14f, 15.06f, 15.74f, 15.22f, 15.26f, 18.14f,
    15.26f, 15.76f, 16.05f, 18.75f, 24.02f, 21.71f, 18.82f, 18.33f, 24.16f, 25.03f, 22.73f, 22.74f,
    24.56f, 24.3f, 25.02f, 23.32f, 21.42f, 21.2f, 21.2f, 18.83f, 18.83f, 18.83f, 22.74f, 20.06f,
    23.14f, 23.1f, 19.59f, 18.82f, 23.53f, 23.02f, 20.21f, 18.82f, 20.27f, 18.83f, 18.82f, 18.82f,
    22.67f, 19.5f, 18.83f, 18.82f, 22.03f, 21.03f, 23.49f, 21.63f, 17.9f, 17.82f, 18.4f, 18.59f,
    15.67f, 16.23f, 16.69f, 17.44f, 15.53f, 14.63f, 12.57f, 11.98f, 12.18f, 10.75f, 10.04f, 9.02f,
    13.39f, 11.88f, 10.44f, 10.11f, 10.98f, 11.48f, 10.87f, 9.63f, 11.62f, 11.29f, 9.5f, 8.67f,
    9.31f, 9.33f, 9.19f, 8.51f, 11.43f, 18.59f, 22.64f, 22.64f, 18.23f, 18.83f, 19.68f, 21.07f,
    18.23f, 18.83f, 20.08f, 20.67f, 18.82f, 18.82f, 18.82f, 20.08f, 15.05f, 18.17f, 21.07f, 24.0f,
    20.39f, 24.67f, 26.24f, 26.72f, 24.66f, 25.47f, 28.8f, 30.86f, 34.77f, 37.65f, 39.65f, 43.79f,
    40.16f, 43.07f, 43.46f, 42.4f, 42.72f, 42.81f, 43.16f, 41.27f, 42.93f, 41.39f, 41.29f, 40.31f,
    42.03f, 40.52f, 40.51f, 40.57f, 40.58f, 40.16f, 40.07f, 43.98f, 40.91f, 41.63f, 43.5f, 43.4f,
    41.04f, 42.54f, 43.21f, 43.96f, 39.44f, 41.31f, 43.48f, 44.19f, 38.71f, 42.91f, 43.17f, 43.93f,
    43.17f, 42.22f, 39.64f, 38.22f, 43.17f, 40.01f, 40.36f, 39.65f, 40.43f, 36.78f, 36.72f, 35.06f,
    34.21f, 32.13f, 28.91f, 25.93f, 34.75f, 33.22f, 31.12f, 27.84f, 31.38f, 29.09f, 27.17f, 23.48f,
};

static bool s_init;
static ps_utc_t s_start;                 /* first slot */
static ps_utc_t s_now0;                  /* demo "now" at start */
static int64_t s_t0_ms;
static pr_store_t s_store;
static set_all_t s_cfg;
static app_plug_rt_t s_rt[PS_MAX_PLUGS];
static char s_pin[8];
static ps_time_ms_t s_pin_until;

static int64_t mono_ms(void) { return esp_timer_get_time() / 1000; }

static void demo_init(void)
{
    s_init = true;
    setenv("TZ", "EET-2EEST,M3.5.0/3,M10.5.0/4", 1);
    tzset();
    pr_init(&s_store);
    pr_parse_iso_utc("2026-11-24T22:00:00Z", &s_start);
    for (int i = 0; i < 192; i++) {
        s_store.s[i].start = s_start + (ps_utc_t)PS_SLOT_SEC * i;
        s_store.s[i].price = k_prices[i];
    }
    s_store.n = 192;
    s_now0 = s_start + 20 * 3600 + 45 * 60;   /* 25.11. 20:45 */
    s_t0_ms = mono_ms();

    set_defaults(&s_cfg);
    snprintf(s_cfg.net.ssid, sizeof s_cfg.net.ssid, "KotiWiFi");
    snprintf(s_cfg.net.sh_host, sizeof s_cfg.net.sh_host, "shelly-XX-eu.shelly.cloud");
    s_cfg.plug_count = UI_DEMO_PLUGS;
    static const char *const ids[4] = {"a0b1c2d3e4f5", "a0b1c2d3e4f6", "a0b1c2d3e4f7", "a0b1c2d3e4f8"};
    for (int i = 0; i < UI_DEMO_PLUGS; i++) {
        set_plug_defaults(&s_cfg.plug[i], i);
        snprintf(s_cfg.plug[i].id, sizeof s_cfg.plug[i].id, "%s", ids[i]);
        if (i == 1) {
            s_cfg.plug[i].thr.on_below = 8.5f;
            s_cfg.plug[i].thr.off_above = 15.0f;
        }
        if (i == 2) {
            s_cfg.plug[i].mode = CTL_MODE_MANUAL;
        }
        ctl_state_init(&s_rt[i].ctl);
        s_rt[i].st.found = true;
        s_rt[i].st.online = !(UI_DEMO_SCENARIO == 3 && i == 0);
        s_rt[i].st.on = i == 0;
        s_rt[i].st.power_w = i == 0 ? 1205.0f : 0.0f;
        s_rt[i].st.voltage_v = 238.0f;
        s_rt[i].st.energy_wh = 3420.0f + 100.0f * i;
        s_rt[i].st.temp_c = 46.0f;
        snprintf(s_rt[i].st.model, sizeof s_rt[i].st.model, "S3PL-20112EU");
        s_rt[i].st_at = 1;
        if (!s_rt[i].st.online) {
            s_rt[i].st.found = false;
            snprintf(s_rt[i].err, sizeof s_rt[i].err, "DEVICE_OFFLINE");
        }
    }
    ESP_LOGW(TAG, "UI demo data: %d plug(s), scenario %d", UI_DEMO_PLUGS, UI_DEMO_SCENARIO);
}

static ps_utc_t demo_now(void) { return s_now0 + (ps_utc_t)((mono_ms() - s_t0_ms) / 1000) * UI_DEMO_SPEED; }

/* A tiny stand-in for the app task: run the controller for each plug on every snapshot. */
static void demo_tick(ps_utc_t now)
{
    float price = 0;
    bool have = pr_price_at(&s_store, now, &price);
    for (int i = 0; i < UI_DEMO_PLUGS; i++) {
        app_plug_rt_t *r = &s_rt[i];
        if (!r->st.online) {
            continue;
        }
        ctl_cmd_t c = ctl_evaluate(s_cfg.plug[i].mode, &s_cfg.plug[i].thr, &r->ctl, have, price, true, r->st.on);
        if (c.send) {
            r->st.on = c.on;
            ctl_command_done(&r->ctl, c.on);
        }
        r->st.power_w = r->st.on ? 1205.0f - 300.0f * i : 0.0f;
        r->st.current_a = r->st.power_w / r->st.voltage_v;
    }
}

void app_get_snapshot(app_snapshot_t *out)
{
    if (!s_init) {
        demo_init();
    }
    ps_utc_t now = demo_now();
    demo_tick(now);
    memset(out, 0, sizeof *out);
    out->cfg = s_cfg;
    snprintf(out->key_mask, sizeof out->key_mask, "\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2" "3f9c");
    out->prices = s_store;
    out->prices_at = now;
    memcpy(out->plug, s_rt, sizeof s_rt);
    out->net = UI_DEMO_SCENARIO == 2 ? NET_CONNECTING : NET_CONNECTED;
    snprintf(out->ip, sizeof out->ip, "192.168.1.57");
    out->rssi = -52;
    out->shelly_ok = !(UI_DEMO_SCENARIO == 3);
    out->time_valid = UI_DEMO_SCENARIO != 2;
    out->now = now;
    out->setup_mode = UI_DEMO_SCENARIO == 1;
    if (out->setup_mode) {
        snprintf(out->ap_ssid, sizeof out->ap_ssid, "Porssi-Setup-7F3A");
        snprintf(out->ap_pass, sizeof out->ap_pass, "58472913");
    }
    snprintf(out->pin, sizeof out->pin, "%s", s_pin);
    out->pin_until = s_pin_until;
    if (UI_DEMO_SCENARIO == 2) {
        out->prices.n = 0;
    }
}

void app_plug_switch(int i, bool on)
{
    if (i < 0 || i >= UI_DEMO_PLUGS) {
        return;
    }
    s_rt[i].st.on = on;
    ctl_manual_switch(s_cfg.plug[i].mode, &s_rt[i].ctl);
    ESP_LOGI(TAG, "switch %d -> %d", i, on);
}

void app_plug_set_control(int i, ctl_mode_t m, ctl_thr_t t)
{
    if (i < 0 || i >= UI_DEMO_PLUGS) {
        return;
    }
    s_cfg.plug[i].mode = m;
    s_cfg.plug[i].thr = t;
    ctl_settings_changed(&s_rt[i].ctl);
    ESP_LOGI(TAG, "control %d: %s %.1f/%.1f", i, m == CTL_MODE_AUTO ? "AUTO" : "MANUAL", (double)t.on_below, (double)t.off_above);
}

void app_set_ui_page(uint8_t page) { s_cfg.ui_page = page; }
void app_set_display(const set_disp_t *d) { if (set_disp_valid(d)) s_cfg.disp = *d; }

void app_setup_page_open(void)
{
    snprintf(s_pin, sizeof s_pin, "482913");
    s_pin_until = mono_ms() + 600000;
}

void app_setup_page_close(void)
{
    s_pin[0] = 0;
    s_pin_until = 0;
}

void app_enter_setup_mode(void) { ESP_LOGW(TAG, "demo: enter setup mode (restart)"); }
void app_restart(void) { ESP_LOGW(TAG, "demo: restart"); }

#endif /* UI_DEMO_DATA */
