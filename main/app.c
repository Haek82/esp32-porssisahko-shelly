/* app (T9): state, lock and the command API used by the UI (app.h).
 *
 * - The state lives in PSRAM and is guarded by app_lock (FreeRTOS mutex, a leaf: nothing else is
 *   locked, logged or sent over the network while it is held).
 * - UI calls never block on the network: they update the state where the UI must see the change
 *   at once (cmd_pending, mode/thresholds, PIN) and post a command to the app task (app_task.c),
 *   which does the network and NVS work in order.
 * - Secrets (Wi-Fi password, Shelly key) never enter the state: the snapshot holds "" for them
 *   and key_mask from set_mask_secret. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "esp_attr.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "app_priv.h"
#include "ps_port.h"

static const char *TAG = "app";

static SemaphoreHandle_t s_lock;
static QueueHandle_t s_q;
static EXT_RAM_BSS_ATTR app_state_t s_st;

#define QUEUE_LEN 16

/* ---- Lock / state ------------------------------------------------------------------------ */
void app_lock(void)   { xSemaphoreTake(s_lock, portMAX_DELAY); }
void app_unlock(void) { xSemaphoreGive(s_lock); }
app_state_t *app_state(void) { return &s_st; }
QueueHandle_t app_queue(void) { return s_q; }

void app_compose_plug(int i)
{
    if (i < 0 || i >= PS_MAX_PLUGS) {
        return;
    }
    app_plug_rt_t *rt = &s_st.pub.plug[i];
    const char *e = s_st.cmd_err[i][0] ? s_st.cmd_err[i] : s_st.poll_err[i];
    size_t n = strnlen(e, sizeof rt->err - 1);
    memcpy(rt->err, e, n);
    rt->err[n] = 0;
    rt->cmd_pending = s_st.pending[i] > 0;
}

/* ---- RTC flag: "boot into setup mode" ------------------------------------------------------
 * RTC_NOINIT survives esp_restart() but is random after power-on. A magic pair plus the reset
 * reason (software reset) makes a random value harmless; the flag is cleared at once on boot, so
 * any later restart (e.g. the setup page's restart after saving) boots normally. (nav pattern) */
#define SETUP_FLAG_MAGIC 0x5E7A9D11u
static RTC_NOINIT_ATTR uint32_t s_setup_flag[2];

bool app_boot_take_setup_flag(void)
{
    bool set = s_setup_flag[0] == SETUP_FLAG_MAGIC && s_setup_flag[1] == ~SETUP_FLAG_MAGIC &&
               esp_reset_reason() == ESP_RST_SW;
    s_setup_flag[0] = s_setup_flag[1] = 0;
    return set;
}

void app_restart_into_setup(void)
{
    s_setup_flag[0] = SETUP_FLAG_MAGIC;
    s_setup_flag[1] = ~SETUP_FLAG_MAGIC;
    ESP_LOGW(TAG, "restarting into setup mode");
    vTaskDelay(pdMS_TO_TICKS(100));   /* let the log line out */
    esp_restart();
}

void app_restart_normal(void)
{
    s_setup_flag[0] = s_setup_flag[1] = 0;
    ESP_LOGW(TAG, "restarting");
    vTaskDelay(pdMS_TO_TICKS(100));
    esp_restart();
}

/* ---- Init -------------------------------------------------------------------------------- */
esp_err_t app_init(const set_all_t *cfg, bool setup_mode)
{
    if (!cfg) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_lock) {
        s_lock = xSemaphoreCreateMutex();
        s_q = xQueueCreate(QUEUE_LEN, sizeof(app_cmd_t));
        if (!s_lock || !s_q) {
            return ESP_ERR_NO_MEM;
        }
    }
    app_lock();
    memset(&s_st, 0, sizeof s_st);
    app_snapshot_t *p = &s_st.pub;
    p->cfg = *cfg;
    memset(p->cfg.net.pass, 0, sizeof p->cfg.net.pass);
    memset(p->cfg.net.sh_key, 0, sizeof p->cfg.net.sh_key);
    if (p->cfg.plug_count > PS_MAX_PLUGS) {
        p->cfg.plug_count = PS_MAX_PLUGS;
    }
    set_mask_secret(cfg->net.sh_key, p->key_mask, sizeof p->key_mask);
    pr_init(&p->prices);
    for (int i = 0; i < PS_MAX_PLUGS; i++) {
        ctl_state_init(&p->plug[i].ctl);
        p->plug[i].st.power_w = p->plug[i].st.voltage_v = p->plug[i].st.current_a = NAN;
        p->plug[i].st.energy_wh = p->plug[i].st.temp_c = NAN;
    }
    p->setup_mode = setup_mode;
    p->net = setup_mode ? NET_AP : NET_OFF;
    app_unlock();
    return ESP_OK;
}

void app_set_ap_info(const char *ssid, const char *pass)
{
    if (!s_lock) {
        return;
    }
    app_lock();
    snprintf(s_st.pub.ap_ssid, sizeof s_st.pub.ap_ssid, "%s", ssid ? ssid : "");
    snprintf(s_st.pub.ap_pass, sizeof s_st.pub.ap_pass, "%s", pass ? pass : "");
    app_unlock();
}

/* ---- Public API (app.h) ------------------------------------------------------------------- */
void app_get_snapshot(app_snapshot_t *out)
{
    if (!out) {
        return;
    }
    if (!s_lock) {
        memset(out, 0, sizeof *out);
        return;
    }
    app_lock();
    memcpy(out, &s_st.pub, sizeof *out);
    app_unlock();
    /* the state never holds them; wipe anyway so a future change cannot leak them */
    memset(out->cfg.net.pass, 0, sizeof out->cfg.net.pass);
    memset(out->cfg.net.sh_key, 0, sizeof out->cfg.net.sh_key);
    out->time_valid = net_time_valid();
    out->now = (ps_utc_t)time(NULL);
}

static bool post(app_cmd_type_t type, int plug, bool on)
{
    if (!s_q) {
        return false;
    }
    app_cmd_t c = {.type = (uint8_t)type, .plug = (int8_t)plug, .on = on};
    if (xQueueSend(s_q, &c, 0) != pdTRUE) {
        ESP_LOGW(TAG, "command queue full, command %d dropped", (int)type);
        return false;
    }
    return true;
}

void app_plug_switch(int i, bool on)
{
    if (!s_lock || i < 0 || i >= PS_MAX_PLUGS) {
        return;
    }
    app_lock();
    bool ok = i < s_st.pub.cfg.plug_count && !s_st.pub.setup_mode;
    if (ok) {
        s_st.pending[i]++;
        app_compose_plug(i);
    }
    app_unlock();
    if (ok && !post(APP_CMD_SWITCH, i, on)) {
        app_lock();
        if (s_st.pending[i] > 0) {
            s_st.pending[i]--;
        }
        app_compose_plug(i);
        app_unlock();
    }
}

void app_plug_set_control(int i, ctl_mode_t m, ctl_thr_t t)
{
    if (!s_lock || i < 0 || i >= PS_MAX_PLUGS || (m != CTL_MODE_AUTO && m != CTL_MODE_MANUAL) ||
        !ctl_thr_valid(&t)) {
        ESP_LOGW(TAG, "plug %d: invalid control settings ignored", i + 1);
        return;
    }
    app_lock();
    bool ok = i < s_st.pub.cfg.plug_count && !s_st.pub.setup_mode;
    set_plug_t *p = &s_st.pub.cfg.plug[i];
    bool same = ok && p->mode == m && p->thr.on_below == t.on_below && p->thr.off_above == t.off_above;
    if (ok && !same) {
        /* Shown at once; the app task writes NVS and re-evaluates. Unchanged values do nothing,
         * so "Tallenna" without a change does not cancel a manual override. */
        p->mode = m;
        p->thr = t;
        ctl_settings_changed(&s_st.pub.plug[i].ctl);
        s_st.gen[i]++;
        s_st.adopt_on_price[i] = false;
        s_st.cmd_err[i][0] = 0;
        app_compose_plug(i);
    }
    app_unlock();
    if (ok && !same) {
        post(APP_CMD_SAVE_CTL, i, false);
    }
}

void app_set_ui_page(uint8_t page)
{
    if (!s_lock || page > 2) {
        return;
    }
    app_lock();
    s_st.pub.cfg.ui_page = page;   /* the app task writes it to NVS, at most every 30 s */
    app_unlock();
}

void app_set_display(const set_disp_t *d)
{
    if (!s_lock || !set_disp_valid(d)) {
        ESP_LOGW(TAG, "display: invalid settings ignored");
        return;
    }
    app_lock();
    s_st.pub.cfg.disp = *d;   /* seen by the UI at once; the app task writes NVS */
    app_unlock();
    post(APP_CMD_SAVE_DISP, -1, false);
}

void app_setup_page_open(void)
{
    if (!s_lock) {
        return;
    }
    /* 6 digits, uniform (rejection sampling on the 32-bit random value) */
    uint32_t r;
    do {
        r = esp_random();
    } while (r >= 4294000000u);
    char pin[8];
    snprintf(pin, sizeof pin, "%06lu", (unsigned long)(r % 1000000u));

    app_lock();
    bool ok = !s_st.pub.setup_mode;
    if (ok) {
        memcpy(s_st.pub.pin, pin, sizeof s_st.pub.pin);
        s_st.pub.pin_until = ps_now_ms() + APP_PIN_VALID_MS;
    }
    app_unlock();
    memset(pin, 0, sizeof pin);
    if (ok) {
        post(APP_CMD_PIN_OPEN, -1, false);
    }
}

void app_setup_page_close(void)
{
    if (!s_lock) {
        return;
    }
    app_lock();
    memset(s_st.pub.pin, 0, sizeof s_st.pub.pin);
    s_st.pub.pin_until = 0;
    app_unlock();
    post(APP_CMD_PIN_CLOSE, -1, false);
}

void app_enter_setup_mode(void)
{
    if (!post(APP_CMD_SETUP_MODE, -1, false)) {
        app_restart_into_setup();
    }
}

void app_restart(void)
{
    if (!post(APP_CMD_RESTART, -1, false)) {
        app_restart_normal();
    }
}
