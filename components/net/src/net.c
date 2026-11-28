/* Wi-Fi STA (persistent) / SoftAP, scan, SNTP, HTTPS. See net.h. TARGET ONLY. */
#include "net.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/time.h>
#include <time.h>

#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "lwip/ip4_addr.h"

#include "net_priv.h"

static const char *TAG = "net";

#define BACKOFF_MIN_MS 1000
#define BACKOFF_MAX_MS 30000
#define AP_CHANNEL     6
#define AP_MAX_CLIENTS 2
#define SCAN_MAX_REC   40
#define HTTP_RX_BUF    2048
#define HTTP_TX_BUF    1024

static SemaphoreHandle_t    s_mx;       /* guards the state block below */
static SemaphoreHandle_t    s_http_mx;  /* net_https: one request at a time */
static esp_netif_t         *s_sta_if, *s_ap_if;
static esp_timer_handle_t   s_retry_tmr;
static bool                 s_inited, s_wifi_started, s_sta_wanted, s_sntp_started;
static volatile bool        s_time_ok;          /* clock set (SNTP or fallback) */
static volatile bool        s_time_sntp;        /* SNTP has synced */
static net_state_t          s_state = NET_OFF;
static char                 s_ip[16];
static bool                 s_offline_valid;
static int64_t              s_offline_since_us;
static uint32_t             s_backoff_ms = BACKOFF_MIN_MS;
static volatile bool        s_try_active, s_try_got_ip, s_try_failed;   /* net_sta_try */
static volatile int         s_try_reason;

static void lock(void) { xSemaphoreTake(s_mx, portMAX_DELAY); }
static void unlock(void) { xSemaphoreGive(s_mx); }

static void retry_cb(void *arg)
{
    (void)arg;
    if (s_sta_wanted) {
        esp_wifi_connect();     /* an error here (already connecting) is harmless */
    }
}

static void sntp_sync_cb(struct timeval *tv)
{
    (void)tv;
    s_time_sntp = true;
    s_time_ok = true;
}

static void start_sntp(void)
{
    if (s_sntp_started) {
        return;
    }
    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
#if CONFIG_LWIP_SNTP_MAX_SERVERS >= 2   /* needs CONFIG_LWIP_SNTP_MAX_SERVERS=2, else only pool.ntp.org is used */
    cfg.servers[1] = "time.google.com";
    cfg.num_of_servers = 2;
#endif
    cfg.wait_for_sync = false;
    cfg.sync_cb = sntp_sync_cb;
    if (esp_netif_sntp_init(&cfg) == ESP_OK) {
        s_sntp_started = true;
    } else {
        ESP_LOGW(TAG, "SNTP start failed");
    }
}

static void mark_offline(void)   /* caller holds the lock */
{
    s_ip[0] = 0;
    if (!s_offline_valid) {
        s_offline_valid = true;
        s_offline_since_us = esp_timer_get_time();
    }
}

static void wifi_ev(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (s_sta_wanted) {
            esp_wifi_connect();
        }
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        if (s_try_active && !s_try_failed) {
            const wifi_event_sta_disconnected_t *d = data;
            s_try_reason = d ? d->reason : 0;
            s_try_failed = true;
        }
        if (!s_sta_wanted) {
            return;
        }
        lock();
        s_state = NET_CONNECTING;
        mark_offline();
        uint32_t wait = s_backoff_ms;
        s_backoff_ms = s_backoff_ms * 2 > BACKOFF_MAX_MS ? BACKOFF_MAX_MS : s_backoff_ms * 2;
        unlock();
        esp_timer_stop(s_retry_tmr);
        esp_timer_start_once(s_retry_tmr, (uint64_t)wait * 1000);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *e = data;
        lock();
        if (s_sta_wanted) {
            s_state = NET_CONNECTED;
        }
        snprintf(s_ip, sizeof s_ip, IPSTR, IP2STR(&e->ip_info.ip));
        s_offline_valid = false;
        s_backoff_ms = BACKOFF_MIN_MS;
        unlock();
        if (s_try_active) {
            s_try_got_ip = true;        /* setup-page test: no SNTP (see README) */
        }
        if (s_sta_wanted) {
            start_sntp();
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP) {
        lock();
        if (s_sta_wanted) {
            s_state = NET_CONNECTING;
        }
        mark_offline();
        unlock();
    }
}

esp_err_t net_init(void)
{
    if (s_inited) {
        return ESP_OK;
    }
    /* IDF logs the SSID (wifi) and the IP/netmask/gateway (esp_netif_handlers) at INFO. */
    esp_log_level_set("wifi", ESP_LOG_WARN);
    esp_log_level_set("esp_netif_handlers", ESP_LOG_WARN);
    esp_log_level_set("wifi_init", ESP_LOG_WARN);

    s_mx = xSemaphoreCreateMutex();
    s_http_mx = xSemaphoreCreateMutex();
    if (!s_mx || !s_http_mx) {
        return ESP_ERR_NO_MEM;
    }
    esp_err_t e = esp_netif_init();
    if (e != ESP_OK) {
        return e;
    }
    e = esp_event_loop_create_default();
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) {
        return e;
    }
    s_sta_if = esp_netif_create_default_wifi_sta();
    s_ap_if = esp_netif_create_default_wifi_ap();      /* 192.168.4.1/24 + DHCP server */
    if (!s_sta_if || !s_ap_if) {
        return ESP_FAIL;
    }
    const esp_timer_create_args_t ta = {.callback = retry_cb, .name = "net_retry"};
    e = esp_timer_create(&ta, &s_retry_tmr);
    if (e != ESP_OK) {
        return e;
    }

    wifi_init_config_t wic = WIFI_INIT_CONFIG_DEFAULT();
    wic.nvs_enable = 0;                 /* credentials come from the settings component, never the Wi-Fi NVS area */
    /* Buffers for PSRAM (CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP): dynamic TX, a modest static RX set. The PSRAM
     * TX buffers need a cache of internal-RAM frames (0 broke the WPA2 handshake in nav-display). */
    wic.static_rx_buf_num = 8;
    wic.dynamic_rx_buf_num = 16;
    wic.tx_buf_type = 1;
    wic.static_tx_buf_num = 0;
    wic.dynamic_tx_buf_num = 16;
    wic.cache_tx_buf_num = 16;
    wic.rx_mgmt_buf_type = 1;
    wic.rx_mgmt_buf_num = 5;
    wic.mgmt_sbuf_num = 8;
    e = esp_wifi_init(&wic);
    if (e != ESP_OK) {
        return e;
    }
    esp_wifi_set_storage(WIFI_STORAGE_RAM);
    e = esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_ev, NULL);
    if (e == ESP_OK) {
        e = esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, wifi_ev, NULL);
    }
    if (e != ESP_OK) {
        return e;
    }
    s_inited = true;
    return ESP_OK;
}

esp_err_t net_sta_start(const char *ssid, const char *pass)
{
    if (!s_inited) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!ssid || !ssid[0] || strlen(ssid) > 32 || (pass && strlen(pass) > 63)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!pass) {
        pass = "";
    }
    wifi_config_t wc = {0};
    memcpy(wc.sta.ssid, ssid, strlen(ssid));
    memcpy(wc.sta.password, pass, strlen(pass));
    wc.sta.threshold.authmode = pass[0] ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
    wc.sta.pmf_cfg.capable = true;
    wc.sta.pmf_cfg.required = false;
    wc.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    wc.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    wc.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;

    lock();
    s_sta_wanted = true;
    s_state = NET_CONNECTING;
    s_backoff_ms = BACKOFF_MIN_MS;
    s_offline_valid = true;
    s_offline_since_us = esp_timer_get_time();
    s_ip[0] = 0;
    unlock();

    esp_err_t e = esp_wifi_set_mode(WIFI_MODE_STA);
    if (e == ESP_OK) {
        e = esp_wifi_set_config(WIFI_IF_STA, &wc);
    }
    memset(&wc, 0, sizeof wc);
    if (e != ESP_OK) {
        return e;
    }
    if (!s_wifi_started) {
        e = esp_wifi_start();           /* STA_START event connects */
        s_wifi_started = (e == ESP_OK);
    } else {
        esp_wifi_disconnect();
        e = esp_wifi_connect();
        if (e == ESP_ERR_WIFI_CONN) {
            e = ESP_OK;
        }
    }
    return e;
}

/* Wi-Fi disconnect reason: 201 = no AP found with that name. Everything else during a try (4-way handshake
 * timeout 15/204, auth 2/202, association 203, 205 ...) is reported as a failed authentication. */
esp_err_t net_sta_try(const char *ssid, const char *pass, int timeout_ms)
{
    if (!s_inited || net_state() != NET_AP) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!ssid || !ssid[0] || strlen(ssid) > 32 || (pass && strlen(pass) > 63)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!pass) {
        pass = "";
    }
    if (timeout_ms <= 0) {
        timeout_ms = 15000;
    }
    s_try_active = false;
    esp_wifi_disconnect();              /* drop a previous try; its disconnect event is ignored below */
    vTaskDelay(pdMS_TO_TICKS(300));

    wifi_config_t wc = {0};
    memcpy(wc.sta.ssid, ssid, strlen(ssid));
    memcpy(wc.sta.password, pass, strlen(pass));
    wc.sta.threshold.authmode = pass[0] ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
    wc.sta.pmf_cfg.capable = true;
    wc.sta.pmf_cfg.required = false;
    wc.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    wc.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    wc.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    esp_err_t e = esp_wifi_set_config(WIFI_IF_STA, &wc);
    memset(&wc, 0, sizeof wc);
    if (e != ESP_OK) {
        return e;
    }
    s_try_got_ip = false;
    s_try_failed = false;
    s_try_reason = 0;
    s_try_active = true;
    e = esp_wifi_connect();
    if (e != ESP_OK) {
        s_try_active = false;
        return e;
    }
    for (int waited = 0; waited < timeout_ms; waited += 100) {
        if (s_try_got_ip) {
            return ESP_OK;              /* stays connected: net_https now runs over the station */
        }
        if (s_try_failed) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    esp_err_t r = ESP_ERR_TIMEOUT;
    if (s_try_got_ip) {
        r = ESP_OK;
    } else if (s_try_failed) {
        r = s_try_reason == WIFI_REASON_NO_AP_FOUND ? ESP_ERR_NOT_FOUND : ESP_ERR_INVALID_RESPONSE;
    }
    if (r != ESP_OK) {
        s_try_active = false;
        esp_wifi_disconnect();
    }
    return r;
}

void net_sta_try_end(void)
{
    if (!s_inited) {
        return;
    }
    s_try_active = false;
    if (net_state() == NET_AP) {
        esp_wifi_disconnect();
        lock();
        s_ip[0] = 0;
        unlock();
    }
}

net_state_t net_state(void)
{
    if (!s_mx) {
        return NET_OFF;
    }
    lock();
    net_state_t s = s_state;
    unlock();
    return s;
}

bool net_ip(char *buf, size_t cap)
{
    if (!s_mx || !buf || cap == 0) {
        return false;
    }
    lock();
    bool ok = s_state == NET_CONNECTED && s_ip[0];
    if (ok) {
        snprintf(buf, cap, "%s", s_ip);
    } else {
        buf[0] = 0;
    }
    unlock();
    return ok;
}

int8_t net_rssi(void)
{
    if (net_state() != NET_CONNECTED) {
        return 0;
    }
    wifi_ap_record_t ap;
    return esp_wifi_sta_get_ap_info(&ap) == ESP_OK ? ap.rssi : 0;
}

uint32_t net_offline_ms(void)
{
    if (!s_mx) {
        return 0;
    }
    lock();
    uint32_t ms = 0;
    if (s_state != NET_CONNECTED && s_offline_valid) {
        ms = (uint32_t)((esp_timer_get_time() - s_offline_since_us) / 1000);
    }
    unlock();
    return ms;
}

esp_err_t net_ap_start(char *ssid_out, size_t ssid_cap, char *pass_out, size_t pass_cap)
{
    if (!s_inited) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!ssid_out || ssid_cap < 18 || !pass_out || pass_cap < 9) {
        return ESP_ERR_INVALID_ARG;
    }
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    char ssid[32], pw[12];
    snprintf(ssid, sizeof ssid, "Porssi-Setup-%02X%02X", mac[4], mac[5]);
    snprintf(pw, sizeof pw, "%08u", (unsigned)(esp_random() % 100000000u));

    lock();
    s_sta_wanted = false;       /* setup mode: no background reconnect */
    s_offline_valid = false;
    s_ip[0] = 0;
    s_state = NET_AP;
    unlock();
    esp_timer_stop(s_retry_tmr);
    if (s_wifi_started) {
        esp_wifi_disconnect();
    }

    wifi_config_t wc = {0};
    memcpy(wc.ap.ssid, ssid, strlen(ssid));
    wc.ap.ssid_len = (uint8_t)strlen(ssid);
    memcpy(wc.ap.password, pw, strlen(pw));
    wc.ap.channel = AP_CHANNEL;
    wc.ap.max_connection = AP_MAX_CLIENTS;
    wc.ap.authmode = WIFI_AUTH_WPA2_PSK;
    wc.ap.pairwise_cipher = WIFI_CIPHER_TYPE_CCMP;
    wc.ap.beacon_interval = 100;

    esp_err_t e = esp_wifi_set_mode(WIFI_MODE_APSTA);   /* STA half stays idle, but scanning needs it */
    if (e == ESP_OK) {
        e = esp_wifi_set_config(WIFI_IF_AP, &wc);
    }
    memset(&wc, 0, sizeof wc);
    if (e == ESP_OK) {
        esp_wifi_set_bandwidth(WIFI_IF_AP, WIFI_BW_HT20);
        if (!s_wifi_started) {
            e = esp_wifi_start();
            s_wifi_started = (e == ESP_OK);
        }
    }
    if (e != ESP_OK) {
        memset(pw, 0, sizeof pw);
        return e;
    }

    /* Hand out 192.168.4.1 as the DNS server so phones ask our captive DNS. */
    esp_netif_ip_info_t ip;
    esp_netif_dns_info_t dns = {0};
    if (esp_netif_get_ip_info(s_ap_if, &ip) == ESP_OK) {
        dns.ip.type = ESP_IPADDR_TYPE_V4;
        dns.ip.u_addr.ip4 = ip.ip;
        uint8_t offer = 1;
        esp_netif_dhcps_stop(s_ap_if);
        esp_netif_set_dns_info(s_ap_if, ESP_NETIF_DNS_MAIN, &dns);
        esp_netif_dhcps_option(s_ap_if, ESP_NETIF_OP_SET, ESP_NETIF_DOMAIN_NAME_SERVER, &offer, sizeof offer);
        esp_netif_dhcps_start(s_ap_if);
    }
    if (net_dns_start() != ESP_OK) {
        ESP_LOGW(TAG, "captive DNS not started");
    }
    snprintf(ssid_out, ssid_cap, "%s", ssid);
    snprintf(pass_out, pass_cap, "%s", pw);
    memset(pw, 0, sizeof pw);
    /* The password is shown on the display only; it is never logged. */
    ESP_LOGI(TAG, "setup AP up: channel %d, WPA2, max %d clients", AP_CHANNEL, AP_MAX_CLIENTS);
    return ESP_OK;
}

esp_err_t net_scan(net_ap_info_t *out, int max, int *count)
{
    if (!s_inited || !s_wifi_started) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!out || max <= 0 || !count) {
        return ESP_ERR_INVALID_ARG;
    }
    *count = 0;
    esp_err_t e = esp_wifi_scan_start(NULL, true);
    if (e != ESP_OK) {
        return e;
    }
    uint16_t n = SCAN_MAX_REC;
    wifi_ap_record_t *rec = heap_caps_malloc(sizeof *rec * SCAN_MAX_REC, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!rec) {
        esp_wifi_clear_ap_list();
        return ESP_ERR_NO_MEM;
    }
    e = esp_wifi_scan_get_ap_records(&n, rec);   /* also frees the driver's list */
    if (e != ESP_OK) {
        free(rec);
        return e;
    }
    int cnt = 0;
    for (int i = 0; i < n; i++) {
        if (rec[i].ssid[0] == 0) {
            continue;                              /* hidden */
        }
        const char *s = (const char *)rec[i].ssid;
        int dup = -1;
        for (int k = 0; k < cnt; k++) {
            if (strncmp(out[k].ssid, s, 32) == 0) {
                dup = k;
                break;
            }
        }
        if (dup >= 0) {
            if (rec[i].rssi > out[dup].rssi) {
                out[dup].rssi = rec[i].rssi;
                out[dup].open = rec[i].authmode == WIFI_AUTH_OPEN;
            }
            continue;
        }
        if (cnt >= max) {
            continue;
        }
        memcpy(out[cnt].ssid, s, 32);
        out[cnt].ssid[32] = 0;
        out[cnt].rssi = rec[i].rssi;
        out[cnt].open = rec[i].authmode == WIFI_AUTH_OPEN;
        cnt++;
    }
    free(rec);
    for (int i = 1; i < cnt; i++) {                /* insertion sort, strongest first */
        net_ap_info_t t = out[i];
        int j = i - 1;
        while (j >= 0 && out[j].rssi < t.rssi) {
            out[j + 1] = out[j];
            j--;
        }
        out[j + 1] = t;
    }
    *count = cnt;
    return ESP_OK;
}

bool net_time_valid(void)
{
    return s_time_ok;
}

bool net_time_sntp(void)
{
    return s_time_sntp;
}

esp_err_t net_time_set_fallback(int64_t utc_s)
{
    if (s_time_sntp) {
        return ESP_ERR_INVALID_STATE;
    }
    if (utc_s < 1704067200) {   /* 2024-01-01: not a plausible current time */
        return ESP_ERR_INVALID_ARG;
    }
    int64_t now = (int64_t)time(NULL);
    if (s_time_ok && now - utc_s < 2 && utc_s - now < 2) {
        return ESP_OK;   /* already right to the header's resolution: no step */
    }
    struct timeval tv = {.tv_sec = (time_t)utc_s, .tv_usec = 0};
    if (settimeofday(&tv, NULL) != 0) {
        return ESP_FAIL;
    }
    s_time_ok = true;
    return ESP_OK;
}

/* ---- HTTPS ----------------------------------------------------------------------------- */
typedef struct {
    char   *buf;
    size_t  cap;    /* usable bytes (resp_cap - 1) */
    size_t  len;
    bool    trunc;
    char   *date;   /* res->date */
    size_t  date_cap;
} rx_t;

static esp_err_t http_ev(esp_http_client_event_t *ev)
{
    if (ev->event_id == HTTP_EVENT_ON_HEADER && ev->header_key && ev->header_value &&
        strcasecmp(ev->header_key, "Date") == 0) {
        rx_t *r = ev->user_data;
        size_t n = strlen(ev->header_value);
        if (n < r->date_cap) {
            memcpy(r->date, ev->header_value, n + 1);
        }
        return ESP_OK;
    }
    if (ev->event_id == HTTP_EVENT_ON_DATA && ev->data_len > 0) {
        rx_t *r = ev->user_data;
        size_t room = r->cap - r->len;
        size_t n = (size_t)ev->data_len;
        if (n > room) {
            n = room;
            r->trunc = true;
        }
        memcpy(r->buf + r->len, ev->data, n);
        r->len += n;
    }
    return ESP_OK;
}

static bool method_of(const char *m, esp_http_client_method_t *out)
{
    static const struct {
        const char *n;
        esp_http_client_method_t v;
    } t[] = {
        {"GET", HTTP_METHOD_GET}, {"POST", HTTP_METHOD_POST}, {"PUT", HTTP_METHOD_PUT},
        {"DELETE", HTTP_METHOD_DELETE}, {"PATCH", HTTP_METHOD_PATCH}, {"HEAD", HTTP_METHOD_HEAD},
    };
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++) {
        if (strcmp(m, t[i].n) == 0) {
            *out = t[i].v;
            return true;
        }
    }
    return false;
}

/* "host/path" of the URL, query and fragment cut off: the only form that is ever logged. */
static void safe_url(const char *url, char *out, size_t cap)
{
    const char *p = strstr(url, "://");
    p = p ? p + 3 : url;
    size_t n = strcspn(p, "?#");
    if (n >= cap) {
        n = cap - 1;
    }
    memcpy(out, p, n);
    out[n] = 0;
}

esp_err_t net_https(const char *method, const char *url, const char *content_type, const char *body,
                    char *resp, size_t resp_cap, net_http_result_t *res, int timeout_ms)
{
    esp_http_client_method_t m;
    if (!method || !url || !resp || resp_cap < 2 || !res || !method_of(method, &m) ||
        strncmp(url, "https://", 8) != 0) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(res, 0, sizeof *res);
    resp[0] = 0;
    if (!s_inited) {
        return ESP_ERR_INVALID_STATE;
    }
    if (timeout_ms <= 0) {
        timeout_ms = 10000;
    }
    xSemaphoreTake(s_http_mx, portMAX_DELAY);
    rx_t rx = {.buf = resp, .cap = resp_cap - 1, .date = res->date, .date_cap = sizeof res->date};
    esp_http_client_config_t cfg = {
        .url = url,
        .method = m,
        .timeout_ms = timeout_ms,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .buffer_size = HTTP_RX_BUF,
        .buffer_size_tx = HTTP_TX_BUF,
        .event_handler = http_ev,
        .user_data = &rx,
        .keep_alive_enable = false,
        .disable_auto_redirect = true,   /* never re-send a URL with the Shelly key elsewhere */
        .user_agent = "porssi-panel",
    };
    esp_err_t e;
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) {
        e = ESP_ERR_NO_MEM;
    } else {
        if (content_type && content_type[0]) {
            esp_http_client_set_header(c, "Content-Type", content_type);
        }
        if (body) {
            esp_http_client_set_post_field(c, body, (int)strlen(body));
        }
        e = esp_http_client_perform(c);
        res->status = e == ESP_OK ? esp_http_client_get_status_code(c) : 0;
        esp_http_client_cleanup(c);
    }
    xSemaphoreGive(s_http_mx);
    resp[rx.len] = 0;
    res->len = rx.len;
    res->truncated = rx.trunc;
    if (e != ESP_OK) {
        char u[96];
        safe_url(url, u, sizeof u);
        ESP_LOGW(TAG, "%s %s failed: %s", method, u, esp_err_to_name(e));
    }
    return e;
}
