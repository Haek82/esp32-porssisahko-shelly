/* app (T9): the app task (core 0). All network I/O of the panel runs here, in order:
 *   - commands from the UI (manual switch, control settings, setup page PIN, restarts)
 *   - prices: at start and every hour (retry every 5 min), merged into the store kept across fetches
 *   - plug status every 10 s (sh_cloud_get, all plugs in one request)
 *   - controller every 15 s and right after a poll, a price update or a settings change
 *   - housekeeping: net/time fields, PIN expiry, ui_page save, heap log, offline reminder in the log
 * Network calls are never made with app_lock held. The Shelly key and URLs with it are never logged. */
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "app_priv.h"
#include "app_setup.h"
#include "ps_port.h"
#include "set_nvs.h"
#include "sh_cloud.h"

static const char *TAG = "app";

#define PRICE_URL        "https://api.porssisahko.net/v2/latest-prices.json"
#define PRICE_SLOT_URL   "https://api.porssisahko.net/v2/price.json?date="
#define BACKFILL_MAX     8          /* requests per fetch (DST days need 4-5) */
#define PRICE_BUF_SIZE   (32 * 1024)
#define PRICE_TIMEOUT_MS 15000
#define TASK_STACK       16384      /* TLS handshake + pr_merge_json (store copy on the stack) */
#define TASK_PRIO        5
#define TASK_CORE        0
#define LOOP_MAX_WAIT_MS 1000
#define POLL_LOG_MS      (5 * 60 * 1000)

static TaskHandle_t s_task;
static bool s_setup_mode;
/* Secrets: only here, only used by this task, set once by app_start. */
static char s_host[SH_HOST_LEN];
static char s_key[SH_KEY_LEN];

static char *s_price_buf;                       /* PSRAM */
static EXT_RAM_BSS_ATTR pr_store_t s_scratch;   /* merge target, committed to the state on success */

static ps_time_ms_t s_next_price, s_next_poll, s_next_tick, s_next_heap;
static bool s_tls_logged;

/* poll logging (rate limited) */
static bool s_poll_failing;
static char s_poll_last_err[64];
static ps_time_ms_t s_poll_logged_at;
static int s_poll_fail_count;

/* housekeeping */
static net_state_t s_last_net = (net_state_t)-1;
static bool s_time_logged;          /* "time set by SNTP" logged */
static bool s_http_time_logged;     /* "time set from HTTP Date header" logged */
static uint8_t s_saved_page;
static ps_time_ms_t s_page_saved_at;

/* ---- Helpers ------------------------------------------------------------------------------- */
static ps_time_ms_t now_ms(void) { return ps_now_ms(); }

void app_log_heap(const char *when)
{
    unsigned stack = s_task ? (unsigned)uxTaskGetStackHighWaterMark(s_task) : 0;
    ESP_LOGI(TAG, "heap (%s): internal free %u B (min %u, largest %u), PSRAM free %u B, app stack free %u B",
             when, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), stack);
}

static void first_tls_done(void)
{
    if (!s_tls_logged) {
        s_tls_logged = true;
        app_log_heap("after first TLS request");
    }
}

static void fmt_local(char *buf, size_t cap, ps_utc_t t)
{
    time_t tt = (time_t)t;
    struct tm tm;
    localtime_r(&tt, &tm);
    strftime(buf, cap, "%d.%m. %H:%M", &tm);
}

/* Shelly Cloud errors from sh_cloud ("UNAUTHORIZED: ...", "DEVICE_OFFLINE: ...", "HTTP 500",
 * "Network: ...") as short Finnish texts for the UI (they never contain the key). */
typedef enum { SHE_AUTH, SHE_NET, SHE_OFFLINE, SHE_OTHER } she_t;

static she_t shelly_err_kind(const char *err, int http)
{
    if (strncmp(err, "UNAUTHORIZED", 12) == 0 || http == 401) {
        return SHE_AUTH;
    }
    if (strncmp(err, "DEVICE_OFFLINE", 14) == 0) {
        return SHE_OFFLINE;
    }
    if (strncmp(err, "Network", 7) == 0 || http == 0) {
        return SHE_NET;
    }
    return SHE_OTHER;
}

/** Bytes of s to print so that at most max bytes are used and no UTF-8 sequence is cut. */
static int utf8_prefix(const char *s, int max)
{
    int n = (int)strnlen(s, (size_t)max + 1);
    if (n <= max) {
        return n;
    }
    n = max;
    while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) {
        n--;   /* s[n] would start the cut-off part: back up to a character start */
    }
    return n;
}

/** For the poll (shelly_err and the plug cards). */
static void shelly_err_text(char *out, size_t cap, const char *err, int http)
{
    switch (shelly_err_kind(err, http)) {
    case SHE_AUTH:    snprintf(out, cap, "Shelly: väärä avain (UNAUTHORIZED)"); break;
    case SHE_NET:     snprintf(out, cap, "Shelly: ei verkkoyhteyttä"); break;
    case SHE_OFFLINE: snprintf(out, cap, "Shelly: laite ei ole verkossa"); break;
    default:
        if (err[0]) {
            snprintf(out, cap, "Shelly: %.*s", utf8_prefix(err, 36), err);
        } else {
            snprintf(out, cap, "Shelly: HTTP %d", http);
        }
        break;
    }
}

/** For a failed switch command (plug card). */
static void switch_err_text(char *out, size_t cap, const char *err, int http)
{
    switch (shelly_err_kind(err, http)) {
    case SHE_AUTH:    snprintf(out, cap, "Kytkentä: väärä Shelly-avain"); break;
    case SHE_NET:     snprintf(out, cap, "Kytkentä: ei verkkoyhteyttä"); break;
    case SHE_OFFLINE: snprintf(out, cap, "Kytkentä: laite ei ole verkossa"); break;
    default:
        if (err[0]) {
            snprintf(out, cap, "Kytkentä epäonnistui (%.*s)", utf8_prefix(err, 20), err);
        } else {
            snprintf(out, cap, "Kytkentä epäonnistui (HTTP %d)", http);
        }
        break;
    }
}

typedef enum { PS_UNKNOWN = 0, PS_NOT_FOUND, PS_OFFLINE, PS_OFF, PS_ON } plug_word_t;

static plug_word_t status_word(const sh_status_t *s)
{
    return !s->found ? PS_NOT_FOUND : !s->online ? PS_OFFLINE : s->on ? PS_ON : PS_OFF;
}

static const char *status_text(plug_word_t w)
{
    switch (w) {
    case PS_NOT_FOUND: return "not found on the Shelly account";
    case PS_OFFLINE:   return "offline";
    case PS_OFF:       return "OFF";
    case PS_ON:        return "ON";
    default:           return "unknown";
    }
}

/** Current price; false when the clock is not set or the store has no slot for now. Lock held. */
static bool price_now_locked(app_state_t *st, ps_utc_t now, bool time_valid, float *price)
{
    return time_valid && pr_price_at(&st->pub.prices, now, price);
}

/* ---- Prices -------------------------------------------------------------------------------- */
/* Clock fallback: while SNTP has not synced (e.g. NTP blocked), take the time from the price API's
 * HTTP "Date" header (TLS-verified server, 1 s resolution). SNTP overrides it as soon as it syncs. */
static void time_from_http_date(const char *date)
{
    ps_utc_t t;
    if (net_time_sntp() || !date[0] || !pr_parse_http_date(date, &t)) {
        return;
    }
    bool was_valid = net_time_valid();
    if (net_time_set_fallback(t) != ESP_OK) {
        return;
    }
    if (!s_http_time_logged) {
        s_http_time_logged = true;
        char b[24];
        fmt_local(b, sizeof b, t);
        ESP_LOGI(TAG, "time set from HTTP Date header: %s (local), SNTP not synced yet", b);
    }
    if (!was_valid) {
        s_next_tick = 0;
    }
}

/* latest-prices.json starts at 00:00 CET (= 01:00 Finnish time); fetch the missing slots of the current
 * local day one by one from v2/price.json. Works on the scratch copy, commits once, no lock during I/O. */
static void backfill_today(void)
{
    if (!net_time_valid()) {
        return;
    }
    app_lock();
    s_scratch = app_state()->pub.prices;
    app_unlock();
    ps_utc_t first = pr_first_start(&s_scratch);
    if (first == 0) {
        return;
    }
    time_t tnow = time(NULL);
    struct tm lt;
    localtime_r(&tnow, &lt);
    lt.tm_hour = lt.tm_min = lt.tm_sec = 0;
    lt.tm_isdst = -1;
    time_t t = mktime(&lt);

    int done = 0, status = 0;
    bool failed = false;
    for (; (ps_utc_t)t < first && done < BACKFILL_MAX; t += PS_SLOT_SEC) {
        if (pr_index_at(&s_scratch, (ps_utc_t)t) >= 0) {
            continue;
        }
        struct tm ut;
        time_t tt = t;
        gmtime_r(&tt, &ut);
        char url[sizeof PRICE_SLOT_URL + 24];
        size_t o = (size_t)snprintf(url, sizeof url, "%s", PRICE_SLOT_URL);
        strftime(url + o, sizeof url - o, "%Y-%m-%dT%H:%M:%SZ", &ut);

        net_http_result_t r = {0};
        float price = 0;
        esp_err_t e = net_https("GET", url, NULL, NULL, s_price_buf, PRICE_BUF_SIZE, &r, PRICE_TIMEOUT_MS);
        status = r.status;
        if (e != ESP_OK || r.status != 200 || r.truncated ||
            pr_parse_single_json(s_price_buf, r.len, &price) != PS_OK ||
            pr_set_slot(&s_scratch, (ps_utc_t)t, price) != PS_OK) {
            failed = true;
            break;
        }
        done++;
    }
    if (done > 0) {
        app_lock();
        app_state()->pub.prices = s_scratch;
        app_unlock();
        s_next_tick = 0;
        char b[24];
        fmt_local(b, sizeof b, first);
        ESP_LOGI(TAG, "prices: backfilled %d slot(s) before %s", done, b);
    }
    if (failed) {
        ESP_LOGW(TAG, "prices: backfill failed (HTTP %d), retry at next fetch", status);
    }
}

static void fetch_prices(void)
{
    net_http_result_t r = {0};
    char err[48] = "";
    int n_parsed = 0, n_store = 0;
    ps_utc_t last_end = 0;

    esp_err_t e = net_https("GET", PRICE_URL, NULL, NULL, s_price_buf, PRICE_BUF_SIZE, &r, PRICE_TIMEOUT_MS);
    first_tls_done();
    if (e == ESP_OK) {
        time_from_http_date(r.date);   /* before the merge: drop_before needs the clock */
    }
    if (e != ESP_OK) {
        snprintf(err, sizeof err, "Hintoja ei saatu (verkkovirhe)");
    } else if (r.status != 200) {
        snprintf(err, sizeof err, "Hintoja ei saatu (HTTP %d)", r.status);
    } else if (r.truncated) {
        snprintf(err, sizeof err, "Hintavastaus liian suuri");
    } else {
        bool tv = net_time_valid();
        ps_utc_t now = (ps_utc_t)time(NULL);
        ps_utc_t drop_before = tv ? now - 24 * 3600 : 0;
        app_lock();
        s_scratch = app_state()->pub.prices;     /* only this task changes the store */
        app_unlock();
        ps_err_t pe = pr_merge_json(&s_scratch, s_price_buf, r.len, drop_before, &n_parsed);
        if (pe != PS_OK) {
            snprintf(err, sizeof err, "Hintatiedot virheelliset");
        } else if (n_parsed == 0) {
            snprintf(err, sizeof err, "Vastauksessa ei hintoja");
        } else {
            app_lock();
            app_state_t *st = app_state();
            st->pub.prices = s_scratch;
            st->pub.prices_at = now;
            st->pub.price_err[0] = 0;
            app_unlock();
            n_store = s_scratch.n;
            last_end = pr_last_end(&s_scratch);
            backfill_today();   /* clobbers s_scratch; n_store/last_end are already read */
        }
    }

    if (err[0]) {
        app_lock();
        snprintf(app_state()->pub.price_err, sizeof app_state()->pub.price_err, "%s", err);
        app_unlock();
        ESP_LOGW(TAG, "prices: fetch failed (%s, %s, HTTP %d), retry in 5 min", err, esp_err_to_name(e), r.status);
        s_next_price = now_ms() + APP_PRICE_RETRY_MS;
    } else {
        char until[24];
        fmt_local(until, sizeof until, last_end);
        ESP_LOGI(TAG, "prices: %u B, %d slots parsed, store %d slots up to %s", (unsigned)r.len, n_parsed, n_store,
                 until);
        s_next_price = now_ms() + APP_PRICE_OK_MS;
        s_next_tick = 0;   /* new prices: evaluate at once */
    }
}

/* ---- Plug polling -------------------------------------------------------------------------- */
static void poll_plugs(void)
{
    char ids[PS_MAX_PLUGS][SH_ID_LEN];
    const char *idp[PS_MAX_PLUGS];
    uint8_t ch[PS_MAX_PLUGS];
    int n;

    s_next_poll = now_ms() + APP_POLL_MS;
    app_lock();
    app_state_t *st = app_state();
    n = st->pub.cfg.plug_count;
    for (int i = 0; i < n; i++) {
        memcpy(ids[i], st->pub.cfg.plug[i].id, SH_ID_LEN);
        ids[i][SH_ID_LEN - 1] = 0;
        idp[i] = ids[i];
        ch[i] = st->pub.cfg.plug[i].channel;
    }
    app_unlock();
    if (n == 0) {
        return;
    }

    sh_status_t out[PS_MAX_PLUGS];
    int http = 0;
    char err[64] = "";
    esp_err_t e = sh_cloud_get(s_host, s_key, idp, ch, n, out, &http, err, sizeof err);
    first_tls_done();
    ps_time_ms_t t = now_ms();

    /* status changes are logged after the lock */
    plug_word_t chg[PS_MAX_PLUGS] = {PS_UNKNOWN};
    char sherr[48] = "";
    if (e != ESP_OK) {
        shelly_err_text(sherr, sizeof sherr, err, http);
    }

    app_lock();
    st = app_state();
    for (int i = 0; i < n && i < st->pub.cfg.plug_count; i++) {
        app_plug_rt_t *rt = &st->pub.plug[i];
        if (e == ESP_OK) {
            plug_word_t was = rt->st_at == 0 ? PS_UNKNOWN : status_word(&rt->st);
            plug_word_t now_w = status_word(&out[i]);
            if (was != now_w) {
                chg[i] = now_w;
            }
            rt->st = out[i];
            rt->st_at = t;
            snprintf(st->poll_err[i], sizeof st->poll_err[i], "%s",
                     out[i].found ? "" : "Laitetta ei löydy Shelly-tililtä");
        } else {
            /* keep the last values but mark offline (UI shows "ei yhteyttä" with the reason) */
            rt->st.online = false;
            snprintf(st->poll_err[i], sizeof st->poll_err[i], "%s", sherr);
        }
        app_compose_plug(i);
    }
    st->pub.shelly_ok = e == ESP_OK;
    snprintf(st->pub.shelly_err, sizeof st->pub.shelly_err, "%s", sherr);
    app_unlock();

    for (int i = 0; i < n; i++) {
        if (chg[i] != PS_UNKNOWN) {
            ESP_LOGI(TAG, "plug %d: %s", i + 1, status_text(chg[i]));
        }
    }
    if (e == ESP_OK) {
        if (s_poll_failing) {
            ESP_LOGI(TAG, "Shelly poll OK again after %d failure(s)", s_poll_fail_count);
        }
        s_poll_failing = false;
        s_poll_fail_count = 0;
        s_poll_last_err[0] = 0;
    } else {
        s_poll_fail_count++;
        bool new_err = !s_poll_failing || strcmp(err, s_poll_last_err) != 0;
        if (new_err || t - s_poll_logged_at >= POLL_LOG_MS) {
            ESP_LOGW(TAG, "Shelly poll failed: %s (HTTP %d, %d in a row)", err[0] ? err : esp_err_to_name(e), http,
                     s_poll_fail_count);
            s_poll_logged_at = t;
        }
        s_poll_failing = true;
        snprintf(s_poll_last_err, sizeof s_poll_last_err, "%s", err);
    }
    s_next_tick = 0;   /* evaluate right after every poll (first status at boot included) */
}

/* ---- Switching ----------------------------------------------------------------------------- */
typedef struct {
    char    id[SH_ID_LEN];
    uint8_t ch;
} plug_addr_t;

static bool plug_addr(int i, plug_addr_t *a)
{
    app_state_t *st = app_state();
    if (i < 0 || i >= st->pub.cfg.plug_count) {
        return false;
    }
    memcpy(a->id, st->pub.cfg.plug[i].id, SH_ID_LEN);
    a->id[SH_ID_LEN - 1] = 0;
    a->ch = st->pub.cfg.plug[i].channel;
    return true;
}

static esp_err_t plug_set(const plug_addr_t *a, bool on, char *err, size_t errlen)
{
    int http = 0;
    char e_raw[64] = "";
    esp_err_t e = sh_cloud_set(s_host, s_key, a->id, a->ch, on, &http, e_raw, sizeof e_raw);
    first_tls_done();
    if (e != ESP_OK) {
        switch_err_text(err, errlen, e_raw, http);
        ESP_LOGW(TAG, "  -> failed: %s (HTTP %d)", e_raw[0] ? e_raw : esp_err_to_name(e), http);
    }
    return e;
}

static void handle_switch(int i, bool on)
{
    plug_addr_t a;
    app_lock();
    bool ok = plug_addr(i, &a);
    ctl_mode_t mode = ok ? app_state()->pub.cfg.plug[i].mode : CTL_MODE_MANUAL;
    uint32_t gen = ok ? app_state()->gen[i] : 0;   /* as ctl_tick: settings changed during the command? */
    if (!ok && i >= 0 && i < PS_MAX_PLUGS) {
        app_state_t *st = app_state();
        if (st->pending[i] > 0) {
            st->pending[i]--;
        }
        app_compose_plug(i);
    }
    app_unlock();
    if (!ok) {
        return;
    }

    ESP_LOGI(TAG, "plug %d: manual %s (%s)", i + 1, on ? "ON" : "OFF", mode == CTL_MODE_AUTO ? "AUTO override" : "KÄSI");
    char err[48] = "";
    esp_err_t e = plug_set(&a, on, err, sizeof err);

    bool tv = net_time_valid();
    ps_utc_t now = (ps_utc_t)time(NULL);
    float price = NAN;
    bool have_price = false;
    int8_t applied = -1;
    bool override = false;
    app_lock();
    app_state_t *st = app_state();
    if (st->pending[i] > 0) {
        st->pending[i]--;
    }
    if (i < st->pub.cfg.plug_count) {
        app_plug_rt_t *rt = &st->pub.plug[i];
        const set_plug_t *p = &st->pub.cfg.plug[i];
        if (e == ESP_OK) {
            /* If the mode/thresholds changed while the command ran, ctl_settings_changed() already
             * reset the controller state: do not turn this switch into an override of the new
             * settings (the next tick evaluates them from scratch). */
            if (p->mode == CTL_MODE_AUTO && gen == st->gen[i]) {
                /* T4 rule: while nothing is applied yet, adopt the current decision first, so the
                 * manual state holds until the next threshold crossing instead of being reverted
                 * on the next tick. Without a price yet, adopt the first decisive one later. */
                have_price = price_now_locked(st, now, tv, &price);
                if (rt->ctl.last_applied == -1) {
                    if (have_price) {
                        ctl_decision_t d = ctl_decide(price, &p->thr);
                        if (d != CTL_KEEP) {
                            rt->ctl.last_applied = (int8_t)d;
                        }
                    } else {
                        st->adopt_on_price[i] = true;
                    }
                }
                ctl_manual_switch(p->mode, &rt->ctl);
                applied = rt->ctl.last_applied;
                override = true;
            }
            rt->st.on = on;
            st->cmd_err[i][0] = 0;
        } else {
            snprintf(st->cmd_err[i], sizeof st->cmd_err[i], "%s", err);
        }
    }
    app_compose_plug(i);
    app_unlock();

    if (e == ESP_OK) {
        if (override) {
            if (have_price) {
                ESP_LOGI(TAG, "  -> done; override until the next crossing (price %.2f c, last applied %d)", price,
                         applied);
            } else {
                ESP_LOGI(TAG, "  -> done; override (no price yet)");
            }
        } else if (mode == CTL_MODE_AUTO) {
            ESP_LOGI(TAG, "  -> done; control settings changed meanwhile: no override, re-evaluated");
        } else {
            ESP_LOGI(TAG, "  -> done");
        }
    }
    s_next_poll = 0;   /* refresh the status after any command */
}

/* ---- Controller ------------------------------------------------------------------------------ */
static void ctl_tick(void)
{
    s_next_tick = now_ms() + APP_TICK_MS;
    if (!net_time_valid()) {
        return;   /* "Haetaan aikaa…": no control before the clock is set */
    }
    bool sent_ok = false;
    for (int i = 0; i < PS_MAX_PLUGS; i++) {
        ps_utc_t now = (ps_utc_t)time(NULL);
        plug_addr_t a;
        ctl_thr_t thr;
        float price = NAN;
        uint32_t gen;
        int8_t before, after;
        ctl_cmd_t c;

        app_lock();
        app_state_t *st = app_state();
        if (!plug_addr(i, &a)) {
            app_unlock();
            break;
        }
        const set_plug_t *p = &st->pub.cfg.plug[i];
        app_plug_rt_t *rt = &st->pub.plug[i];
        thr = p->thr;
        bool have_price = price_now_locked(st, now, true, &price);
        bool known = rt->st_at != 0 && rt->st.found && rt->st.online;
        if (p->mode == CTL_MODE_AUTO && st->adopt_on_price[i] && have_price) {
            /* manual switch happened before any price: treat the first decisive price as applied */
            ctl_decision_t d = ctl_decide(price, &thr);
            if (d != CTL_KEEP) {
                if (rt->ctl.last_applied == -1) {
                    rt->ctl.last_applied = (int8_t)d;
                }
                st->adopt_on_price[i] = false;
            }
        }
        before = rt->ctl.last_applied;
        c = ctl_evaluate(p->mode, &thr, &rt->ctl, have_price, price, known, rt->st.on);
        after = rt->ctl.last_applied;
        gen = st->gen[i];
        if (c.send) {
            st->pending[i]++;
        } else if (after != before) {
            st->cmd_err[i][0] = 0;   /* plug already in the wanted state: nothing left to retry */
        }
        app_compose_plug(i);
        app_unlock();

        if (!c.send) {
            if (after != before && after >= 0) {
                ESP_LOGI(TAG, "plug %d: AUTO %s already (price %.2f c, ON <= %.2f / OFF >= %.2f)", i + 1,
                         after ? "ON" : "OFF", price, thr.on_below, thr.off_above);
            }
            continue;
        }

        ESP_LOGI(TAG, "plug %d: AUTO switch %s (price %.2f c %s %.2f)", i + 1, c.on ? "ON" : "OFF", price,
                 c.on ? "<=" : ">=", c.on ? thr.on_below : thr.off_above);
        char err[48] = "";
        esp_err_t e = plug_set(&a, c.on, err, sizeof err);

        app_lock();
        st = app_state();
        if (st->pending[i] > 0) {
            st->pending[i]--;
        }
        if (i < st->pub.cfg.plug_count) {
            if (e == ESP_OK) {
                if (gen == st->gen[i]) {
                    ctl_command_done(&st->pub.plug[i].ctl, c.on);
                }   /* else: settings changed meanwhile, last_applied was reset: re-evaluate */
                st->pub.plug[i].st.on = c.on;
                st->cmd_err[i][0] = 0;
            } else {
                snprintf(st->cmd_err[i], sizeof st->cmd_err[i], "%s", err);   /* retried next tick */
            }
        }
        app_compose_plug(i);
        app_unlock();
        if (e == ESP_OK) {
            ESP_LOGI(TAG, "  -> done");
            sent_ok = true;
        }
    }
    if (sent_ok) {
        s_next_poll = 0;   /* refresh the status after any command */
    }
}

/* ---- Commands ---------------------------------------------------------------------------- */
static void handle_save_ctl(int i)
{
    ctl_mode_t mode = CTL_MODE_MANUAL;
    ctl_thr_t thr = {0};
    app_lock();
    app_state_t *st = app_state();
    bool ok = i >= 0 && i < st->pub.cfg.plug_count;
    if (ok) {
        mode = st->pub.cfg.plug[i].mode;
        thr = st->pub.cfg.plug[i].thr;
    }
    app_unlock();
    if (!ok) {
        return;
    }
    set_nvs_lock();   /* read-modify-write of the plugs blob; the setup page's save holds it too */
    ps_err_t pe = set_save_plug_control(set_nvs_backend(), i, mode, &thr);
    set_nvs_unlock();
    if (pe != PS_OK) {
        app_lock();
        snprintf(app_state()->cmd_err[i], sizeof app_state()->cmd_err[i], "Asetuksen tallennus epäonnistui");
        app_compose_plug(i);
        app_unlock();
        ESP_LOGE(TAG, "plug %d: saving control settings failed (%d)", i + 1, (int)pe);
    }
    ESP_LOGI(TAG, "plug %d: mode %s, ON <= %.2f, OFF >= %.2f%s", i + 1, mode == CTL_MODE_AUTO ? "AUTO" : "KÄSI",
             thr.on_below, thr.off_above, pe == PS_OK ? "" : " (not saved)");
    s_next_tick = 0;   /* re-evaluate at once */
}

static void handle_save_disp(void)
{
    app_lock();
    set_disp_t d = app_state()->pub.cfg.disp;
    app_unlock();
    ps_err_t pe = set_save_disp(set_nvs_backend(), &d);
    if (d.night) {
        ESP_LOGI(TAG, "display: night mode on %02u:%02u-%02u:%02u%s", d.off_min / 60, d.off_min % 60,
                 d.on_min / 60, d.on_min % 60, pe == PS_OK ? "" : " (not saved)");
    } else {
        ESP_LOGI(TAG, "display: night mode off%s", pe == PS_OK ? "" : " (not saved)");
    }
    if (pe != PS_OK) {
        ESP_LOGE(TAG, "saving display settings failed (%d)", (int)pe);
    }
}

static void save_ui_page(bool force)
{
    app_lock();
    uint8_t pg = app_state()->pub.cfg.ui_page;
    app_unlock();
    ps_time_ms_t t = now_ms();
    if (pg == s_saved_page || (!force && t - s_page_saved_at < APP_PAGE_SAVE_MS)) {
        return;
    }
    if (set_save_ui_page(set_nvs_backend(), pg) == PS_OK) {
        s_saved_page = pg;
    } else {
        ESP_LOGW(TAG, "saving ui page failed");
    }
    s_page_saved_at = t;
}

static void handle_cmd(const app_cmd_t *c)
{
    switch (c->type) {
    case APP_CMD_SWITCH:
        handle_switch(c->plug, c->on);
        break;
    case APP_CMD_SAVE_CTL:
        handle_save_ctl(c->plug);
        break;
    case APP_CMD_SAVE_DISP:
        handle_save_disp();
        break;
    case APP_CMD_PIN_OPEN: {
        char pin[8];
        ps_time_ms_t until;
        app_lock();
        memcpy(pin, app_state()->pub.pin, sizeof pin);
        until = app_state()->pub.pin_until;
        app_unlock();
        pin[sizeof pin - 1] = 0;
        if (s_setup_mode || !pin[0]) {
            break;
        }
        app_setup_set_pin(pin, until);
        memset(pin, 0, sizeof pin);
        esp_err_t e = app_setup_start(false);
        if (e != ESP_OK) {
            app_setup_stop();
            app_lock();
            memset(app_state()->pub.pin, 0, sizeof app_state()->pub.pin);
            app_state()->pub.pin_until = 0;
            app_unlock();
            ESP_LOGE(TAG, "setup page: server start failed: %s", esp_err_to_name(e));
        } else {
            ESP_LOGI(TAG, "setup page opened (new PIN, valid %d min)", APP_PIN_VALID_MS / 60000);
        }
        break;
    }
    case APP_CMD_PIN_CLOSE:
        if (!s_setup_mode) {
            app_setup_stop();
            ESP_LOGI(TAG, "setup page closed");
        }
        break;
    case APP_CMD_SETUP_MODE:
        ESP_LOGW(TAG, "setup mode requested on the panel");
        save_ui_page(true);
        app_restart_into_setup();
        break;
    case APP_CMD_RESTART:
        ESP_LOGW(TAG, "restart requested on the panel");
        save_ui_page(true);
        app_restart_normal();
        break;
    default:
        break;
    }
}

static void drain_cmds(TickType_t wait)
{
    app_cmd_t c;
    QueueHandle_t q = app_queue();
    if (xQueueReceive(q, &c, wait) != pdTRUE) {
        return;
    }
    do {
        handle_cmd(&c);
    } while (xQueueReceive(q, &c, 0) == pdTRUE);
}

/* ---- Housekeeping ------------------------------------------------------------------------- */
static void refresh_net(void)
{
    net_state_t ns = s_setup_mode ? NET_AP : net_state();
    char ip[16] = "";
    if (!s_setup_mode && !net_ip(ip, sizeof ip)) {
        ip[0] = 0;
    }
    int8_t rssi = s_setup_mode ? 0 : net_rssi();
    /* Wi-Fi just lost: the last polled plug states are stale and no command can be sent. Show every
     * plug offline with the reason; the next successful poll (after reconnecting) clears it. */
    bool lost = !s_setup_mode && s_last_net == NET_CONNECTED && ns != NET_CONNECTED;
    app_lock();
    app_state_t *st = app_state();
    st->pub.net = ns;
    memcpy(st->pub.ip, ip, sizeof st->pub.ip);
    st->pub.rssi = rssi;
    st->pub.time_valid = net_time_valid();
    st->pub.now = (ps_utc_t)time(NULL);
    if (lost) {
        for (int i = 0; i < st->pub.cfg.plug_count && i < PS_MAX_PLUGS; i++) {
            st->pub.plug[i].st.online = false;
            snprintf(st->poll_err[i], sizeof st->poll_err[i], "%s", "Ei Wi-Fi-yhteyttä");
            app_compose_plug(i);
        }
    }
    app_unlock();

    if (ns != s_last_net && !s_setup_mode) {
        if (ns == NET_CONNECTED) {
            ESP_LOGI(TAG, "Wi-Fi connected, IP %s, RSSI %d dBm", ip, (int)rssi);
        } else if (s_last_net == NET_CONNECTED) {
            ESP_LOGW(TAG, "Wi-Fi lost, reconnecting");
        }
    }
    s_last_net = ns;
    if (!s_time_logged && net_time_sntp()) {
        s_time_logged = true;
        char b[24];
        fmt_local(b, sizeof b, (ps_utc_t)time(NULL));
        ESP_LOGI(TAG, "time set by SNTP: %s (local)", b);
        s_next_tick = 0;
    }
}

static void housekeeping(void)
{
    ps_time_ms_t t = now_ms();

    /* STA setup page: PIN expiry */
    if (!s_setup_mode) {
        bool expired = false;
        bool locked = app_setup_locked();
        app_lock();
        app_state_t *st = app_state();
        if (locked && !st->pub.pin[0]) {
            locked = false;   /* already closed */
        }
        if (locked || (st->pub.pin[0] && t >= st->pub.pin_until)) {
            memset(st->pub.pin, 0, sizeof st->pub.pin);
            st->pub.pin_until = 0;
            expired = true;
        }
        app_unlock();
        if (locked) {
            app_setup_stop();
            ESP_LOGW(TAG, "setup page locked after 5 wrong PINs: closed");
        } else if (expired) {
            app_setup_stop();
            ESP_LOGI(TAG, "setup page closed (PIN expired)");
        }
    }

    save_ui_page(false);

    if (t >= s_next_heap) {
        s_next_heap = t + APP_HEAP_LOG_MS;
        app_log_heap("periodic");
    }

    /* Owner decision (2026-11-28): never enter setup mode by itself. Without an IP the station keeps
     * reconnecting (net backoff up to 30 s); setup mode only on first boot or from Asetukset ->
     * "Asetustila (oma Wi-Fi)". Log a reminder every 10 min while offline. */
    static ps_time_ms_t s_next_offline_log;
    uint32_t off = net_offline_ms();
    if (!s_setup_mode && off >= APP_OFFLINE_LOG_MS && t >= s_next_offline_log) {
        s_next_offline_log = t + 10 * 60 * 1000;
        ESP_LOGW(TAG, "no IP for %u s, still retrying Wi-Fi (setup mode only from Asetukset)", (unsigned)(off / 1000));
    }
}

/* ---- Task ---------------------------------------------------------------------------------- */
static TickType_t wait_ticks(void)
{
    ps_time_ms_t t = now_ms();
    ps_time_ms_t next = t + LOOP_MAX_WAIT_MS;
    if (!s_setup_mode && net_state() == NET_CONNECTED) {
        if (s_next_price < next) next = s_next_price;
        if (s_next_poll < next) next = s_next_poll;
        if (s_next_tick < next) next = s_next_tick;
    }
    ps_time_ms_t d = next - t;
    if (d <= 0) {
        return 0;
    }
    return pdMS_TO_TICKS(d);
}

static void app_task(void *arg)
{
    (void)arg;
    s_next_heap = now_ms() + APP_HEAP_LOG_MS;
    for (;;) {
        drain_cmds(wait_ticks());
        refresh_net();
        housekeeping();
        if (s_setup_mode || net_state() != NET_CONNECTED) {
            continue;
        }
        if (now_ms() >= s_next_price && s_price_buf) {
            fetch_prices();
            drain_cmds(0);
        }
        if (now_ms() >= s_next_poll) {
            poll_plugs();
            drain_cmds(0);
        }
        if (now_ms() >= s_next_tick) {
            ctl_tick();
        }
    }
}

esp_err_t app_start(const set_net_t *net)
{
    if (s_task) {
        return ESP_OK;
    }
    app_lock();
    s_setup_mode = app_state()->pub.setup_mode;
    s_saved_page = app_state()->pub.cfg.ui_page;
    app_unlock();
    s_page_saved_at = now_ms() - APP_PAGE_SAVE_MS;
    if (net && !s_setup_mode) {
        snprintf(s_host, sizeof s_host, "%s", net->sh_host);
        snprintf(s_key, sizeof s_key, "%s", net->sh_key);
    }
    if (!s_setup_mode) {
        s_price_buf = heap_caps_malloc(PRICE_BUF_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_price_buf) {
            ESP_LOGE(TAG, "no PSRAM for the price buffer: prices disabled");
        }
    }
    s_next_price = s_price_buf ? 0 : INT64_MAX;   /* no buffer: never due (no busy loop) */
    s_next_poll = s_next_tick = 0;
    /* Stack in internal RAM: the task writes NVS (flash), which needs an internal stack. */
    if (xTaskCreatePinnedToCore(app_task, "app", TASK_STACK, NULL, TASK_PRIO, &s_task, TASK_CORE) != pdPASS) {
        ESP_LOGE(TAG, "app task: not enough memory");
        s_task = NULL;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
