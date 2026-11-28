/**
 * @file app_setup.c
 * @brief Setup web server (T10). Endpoints, JSON and security rules: main/web/README.md.
 *
 * Secrets (Wi-Fi password, Shelly auth key, PIN) are never logged and never put into a response:
 * /api/state returns only set_mask_secret() output and a boolean pass_set.
 */
#include "app_setup.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "cJSON.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "sdkconfig.h"

#include "net.h"
#include "ps_json.h"
#include "set.h"
#include "set_nvs.h"
#include "sh.h"
#include "sh_cloud.h"

static const char *TAG = "setup";

#define MAX_BODY       8192
#define MAX_SCAN       20
#define PIN_MAX_WRONG  5
#define PIN_CMP_LEN    8
#define RESTART_MS     1500
#define PORTAL_URL     "http://192.168.4.1/"
#define AP_NET         0xC0A80400u   /* 192.168.4.0/24: the SoftAP's own subnet (net_ap_start default) */
#define AP_MASK        0xFFFFFF00u
#define BODY_MAX_TIMEOUTS 2          /* consecutive recv timeouts (recv_wait_timeout each) before 408 */
#define BODY_DEADLINE_MS  15000      /* the whole body must arrive within this time */
#define JSON_MAX_DEPTH    16         /* our bodies nest 3 deep; keeps cJSON recursion small */
#define STOP_WAIT_MS      2000       /* app_setup_start waits at most this long for a previous stop */

/* The page is embedded with EMBED_TXTFILES "web/setup.html" (a NUL is appended). */
extern const uint8_t setup_html_start[] asm("_binary_setup_html_start");
extern const uint8_t setup_html_end[]   asm("_binary_setup_html_end");

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static httpd_handle_t s_httpd;
static bool s_ap;
static char s_pin[PIN_CMP_LEN];       /* "" = closed */
static int64_t s_pin_until_ms;
static int s_wrong;
static bool s_locked;
static volatile bool s_saved;         /* a save succeeded: refuse further saves until the restart */
static esp_timer_handle_t s_restart_timer;
static volatile bool s_stopping;      /* a helper task is running httpd_stop() on the old server */

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }

/* ---- PIN ----------------------------------------------------------------------------------- */
void app_setup_set_pin(const char *pin, int64_t valid_until_ms)
{
    portENTER_CRITICAL(&s_mux);
    memset(s_pin, 0, sizeof s_pin);
    if (pin && pin[0] && strlen(pin) < sizeof s_pin) {
        strcpy(s_pin, pin);
    }
    s_pin_until_ms = valid_until_ms;
    s_wrong = 0;
    s_locked = false;
    portEXIT_CRITICAL(&s_mux);
}

bool app_setup_locked(void)
{
    portENTER_CRITICAL(&s_mux);
    bool l = s_locked;
    portEXIT_CRITICAL(&s_mux);
    return l;
}

typedef enum { AUTH_OK, AUTH_MISSING, AUTH_WRONG, AUTH_LOCKED, AUTH_EXPIRED, AUTH_CLOSED } auth_t;

static auth_t check_auth(httpd_req_t *req, int *left)
{
    *left = 0;
    if (s_ap) {
        return AUTH_OK;
    }
    char given[PIN_CMP_LEN];
    memset(given, 0, sizeof given);
    size_t hl = httpd_req_get_hdr_value_len(req, "X-Pin");
    bool have = hl > 0;
    bool fits = hl > 0 && hl < sizeof given;
    if (fits) {
        char tmp[PIN_CMP_LEN + 1];
        if (httpd_req_get_hdr_value_str(req, "X-Pin", tmp, sizeof tmp) == ESP_OK) {
            memcpy(given, tmp, hl);
        } else {
            fits = false;
        }
    }

    auth_t res;
    portENTER_CRITICAL(&s_mux);
    if (s_locked) {
        res = AUTH_LOCKED;
    } else if (!s_pin[0]) {
        res = AUTH_CLOSED;
    } else if (now_ms() >= s_pin_until_ms) {
        res = AUTH_EXPIRED;
    } else if (!have) {
        res = AUTH_MISSING;
    } else {
        /* constant-time compare over a fixed length (length mismatch is folded into diff) */
        unsigned diff = fits ? 0u : 1u;
        for (int i = 0; i < PIN_CMP_LEN; i++) {
            diff |= (unsigned)((unsigned char)given[i] ^ (unsigned char)s_pin[i]);
        }
        if (diff == 0) {
            res = AUTH_OK;
        } else {
            s_wrong++;
            if (s_wrong >= PIN_MAX_WRONG) {
                s_locked = true;
                res = AUTH_LOCKED;
            } else {
                res = AUTH_WRONG;
            }
            *left = PIN_MAX_WRONG - s_wrong;
        }
    }
    portEXIT_CRITICAL(&s_mux);
    memset(given, 0, sizeof given);
    if (res == AUTH_LOCKED) {
        ESP_LOGW(TAG, "setup page locked after wrong PINs");
    }
    return res;
}

/* ---- Response helpers ----------------------------------------------------------------------- */
static void common_headers(httpd_req_t *req)
{
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    httpd_resp_set_hdr(req, "X-Frame-Options", "DENY");
}

static esp_err_t send_json_str(httpd_req_t *req, const char *status, const char *json)
{
    common_headers(req);
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, json);
}

/* Takes ownership of obj. */
static esp_err_t send_json(httpd_req_t *req, const char *status, cJSON *obj)
{
    char *s = obj ? cJSON_PrintUnformatted(obj) : NULL;
    cJSON_Delete(obj);
    if (!s) {
        return send_json_str(req, "500 Internal Server Error", "{\"ok\":false,\"error\":\"memory\"}");
    }
    esp_err_t e = send_json_str(req, status, s);
    cJSON_free(s);
    return e;
}

static esp_err_t send_error(httpd_req_t *req, const char *status, const char *code)
{
    char buf[80];
    snprintf(buf, sizeof buf, "{\"ok\":false,\"error\":\"%s\"}", code);
    if (req->method == HTTP_POST) {
        httpd_sess_trigger_close(req->handle, httpd_req_to_sockfd(req)); /* body may be unread */
    }
    return send_json_str(req, status, buf);
}

/* AP mode has no PIN, so the API is only for phones joined to the setup AP (192.168.4.0/24). While
 * the page tests the entered Wi-Fi, the station is also on the home network and port 80 can be
 * reached there: those clients are refused. IPv4 and IPv4-mapped IPv6 peers; anything else fails. */
static bool peer_in_ap_subnet(httpd_req_t *req)
{
    int fd = httpd_req_to_sockfd(req);
    struct sockaddr_storage ss;
    socklen_t sl = sizeof ss;
    memset(&ss, 0, sizeof ss);
    if (fd < 0 || getpeername(fd, (struct sockaddr *)&ss, &sl) != 0) {
        return false;
    }
    uint32_t a;
    if (ss.ss_family == AF_INET) {
        a = ntohl(((const struct sockaddr_in *)&ss)->sin_addr.s_addr);
#if CONFIG_LWIP_IPV6
    } else if (ss.ss_family == AF_INET6) {
        const uint8_t *b = ((const struct sockaddr_in6 *)&ss)->sin6_addr.s6_addr;
        static const uint8_t mapped[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
        if (memcmp(b, mapped, sizeof mapped) != 0) {
            return false;
        }
        a = ((uint32_t)b[12] << 24) | ((uint32_t)b[13] << 16) | ((uint32_t)b[14] << 8) | b[15];
#endif
    } else {
        return false;
    }
    return (a & AP_MASK) == AP_NET;
}

/* Returns true when the call may proceed; otherwise a 403 was sent. */
static bool authorize(httpd_req_t *req)
{
    if (s_ap && !peer_in_ap_subnet(req)) {
        if (req->method == HTTP_POST) {
            httpd_sess_trigger_close(req->handle, httpd_req_to_sockfd(req));
        }
        send_json_str(req, "403 Forbidden", "{\"ok\":false,\"error\":\"network\"}");
        return false;
    }
    int left;
    auth_t a = check_auth(req, &left);
    if (a == AUTH_OK) {
        return true;
    }
    static const char *const reason[] = {"", "missing", "wrong", "locked", "expired", "closed"};
    char buf[96];
    snprintf(buf, sizeof buf, "{\"ok\":false,\"error\":\"pin\",\"reason\":\"%s\",\"left\":%d}", reason[a], left);
    if (req->method == HTTP_POST) {
        httpd_sess_trigger_close(req->handle, httpd_req_to_sockfd(req));
    }
    send_json_str(req, "403 Forbidden", buf);
    return false;
}

/* POST body: JSON content type only (a cross-site form or text/plain POST needs a CORS preflight
 * for application/json and is blocked), size cap MAX_BODY. Returns a parsed object or NULL (response sent).
 * A stalled upload must not hold the (single) server task: each recv waits recv_wait_timeout (10 s);
 * after BODY_MAX_TIMEOUTS timeouts in a row, or when the whole body has not arrived within
 * BODY_DEADLINE_MS (checked after every receive, so the handler ends within about 25 s), the request
 * gets 408 and the connection is closed. Nesting deeper than
 * JSON_MAX_DEPTH is rejected (400) before cJSON recurses on the 12 KB server stack (the build also
 * sets CJSON_NESTING_LIMIT=32 for every cJSON parse, root CMakeLists.txt). */
static cJSON *read_json_body(httpd_req_t *req)
{
    char ct[40] = "";
    httpd_req_get_hdr_value_str(req, "Content-Type", ct, sizeof ct);
    if (strncasecmp(ct, "application/json", 16) != 0) {
        send_error(req, "415 Unsupported Media Type", "content-type");
        return NULL;
    }
    size_t len = req->content_len;
    if (len == 0) {
        send_error(req, "400 Bad Request", "empty");
        return NULL;
    }
    if (len > MAX_BODY) {
        send_error(req, "413 Payload Too Large", "too-large");
        return NULL;
    }
    char *buf = heap_caps_malloc(len + 1, MALLOC_CAP_8BIT);
    if (!buf) {
        send_error(req, "500 Internal Server Error", "memory");
        return NULL;
    }
    size_t got = 0;
    int timeouts = 0;
    int64_t deadline = now_ms() + BODY_DEADLINE_MS;
    while (got < len) {
        int r = httpd_req_recv(req, buf + got, len - got);
        if (r == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < BODY_MAX_TIMEOUTS && now_ms() < deadline) {
            continue;
        }
        if (r <= 0 || now_ms() >= deadline) {
            memset(buf, 0, len);   /* body holds secrets */
            free(buf);
            ESP_LOGW(TAG, "request body incomplete (%u of %u B): 408", (unsigned)got, (unsigned)len);
            send_error(req, "408 Request Timeout", "timeout");
            return NULL;
        }
        timeouts = 0;
        got += (size_t)r;
    }
    buf[len] = '\0';
    if (!ps_json_nesting_ok(buf, len, JSON_MAX_DEPTH)) {
        memset(buf, 0, len);
        free(buf);
        send_error(req, "400 Bad Request", "json");
        return NULL;
    }
    cJSON *root = cJSON_ParseWithLength(buf, len);
    memset(buf, 0, len);
    free(buf);
    if (!root || !cJSON_IsObject(root)) {
        cJSON_Delete(root);
        send_error(req, "400 Bad Request", "json");
        return NULL;
    }
    return root;
}

/* ---- Input helpers --------------------------------------------------------------------------- */
/* Copy string member k into out (cap bytes). Missing / not a string -> "". Sets *too_long when the
 * value does not fit (out is then truncated). trim: strip leading/trailing white space. */
static void get_str(const cJSON *o, const char *k, char *out, size_t cap, bool trim, bool *too_long)
{
    out[0] = '\0';
    *too_long = false;
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(o, k);
    if (!cJSON_IsString(it) || !it->valuestring) {
        return;
    }
    const char *s = it->valuestring;
    size_t n = strlen(s);
    if (trim) {
        while (n && isspace((unsigned char)*s)) {
            s++;
            n--;
        }
        while (n && isspace((unsigned char)s[n - 1])) {
            n--;
        }
    }
    if (n >= cap) {
        *too_long = true;
        n = cap - 1;
    }
    memcpy(out, s, n);
    out[n] = '\0';
}

static bool has_ctrl(const char *s)
{
    for (; *s; s++) {
        if ((unsigned char)*s < 0x20 || *s == 0x7f) {
            return true;
        }
    }
    return false;
}

static bool utf8_ok(const char *s)
{
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        int n;
        if (*p < 0x80) {
            n = 0;
        } else if ((*p & 0xE0) == 0xC0 && *p >= 0xC2) {
            n = 1;
        } else if ((*p & 0xF0) == 0xE0) {
            n = 2;
        } else if ((*p & 0xF8) == 0xF0 && *p <= 0xF4) {
            n = 3;
        } else {
            return false;
        }
        p++;
        while (n--) {
            if ((*p & 0xC0) != 0x80) {
                return false;
            }
            p++;
        }
    }
    return true;
}

/* The key goes into a URL query: only plain visible ASCII without URL-special characters. */
static bool key_chars_ok(const char *k)
{
    for (; *k; k++) {
        unsigned char c = (unsigned char)*k;
        if (c <= 0x20 || c >= 0x7f || strchr("&#%+?\"\\", c)) {
            return false;
        }
    }
    return true;
}

static void copy_str(char *dst, size_t cap, const char *src)
{
    size_t n = strlen(src);
    if (n >= cap) {
        n = cap - 1;
    }
    memcpy(dst, src, n);
    dst[n] = 0;
}

/* The stored Shelly key may be reused (empty key field) only for the stored server: otherwise a
 * page user could send the stored key to a host of their choice. Both hosts are normalized. */
static bool same_host(const char *normalized, const char *stored)
{
    return normalized[0] && stored[0] && strcasecmp(normalized, stored) == 0;
}

static void secure_free(void *p, size_t n)
{
    if (p) {
        memset(p, 0, n);
        free(p);
    }
}

/* ---- Plug list parsing (shared by test and save) ------------------------------------------- */
typedef struct {
    char name[64];
    char id[32];
} plug_in_t;

/* Parses "plugs". Errors go into err (may be NULL) as keys plugs / p<i>name / p<i>id.
 * Returns the number of errors added. */
static int parse_plugs(const cJSON *root, plug_in_t *out, int *count, cJSON *err)
{
    int nerr = 0;
    *count = 0;
    const cJSON *arr = cJSON_GetObjectItemCaseSensitive(root, "plugs");
    if (!arr) {
        return 0;
    }
    if (!cJSON_IsArray(arr)) {
        if (err) cJSON_AddStringToObject(err, "plugs", "Virheellinen pistorasialista");
        return 1;
    }
    int n = cJSON_GetArraySize(arr);
    if (n > PS_MAX_PLUGS) {
        if (err) cJSON_AddStringToObject(err, "plugs", "Pistorasioita voi olla enintään 4");
        return 1;
    }
    for (int i = 0; i < n; i++) {
        const cJSON *p = cJSON_GetArrayItem(arr, i);
        plug_in_t *o = &out[i];
        char key[16];
        bool tl;
        memset(o, 0, sizeof *o);
        if (!cJSON_IsObject(p)) {
            if (err) cJSON_AddStringToObject(err, "plugs", "Virheellinen pistorasialista");
            return nerr + 1;
        }
        get_str(p, "name", o->name, sizeof o->name, true, &tl);
        if (tl || o->name[0] == '\0' || strlen(o->name) >= SET_NAME_LEN || has_ctrl(o->name) ||
            !utf8_ok(o->name)) {
            nerr++;
            if (err) {
                snprintf(key, sizeof key, "p%dname", i);
                cJSON_AddStringToObject(err, key, "Nimi: 1–31 merkkiä");
            }
        }
        get_str(p, "id", o->id, sizeof o->id, true, &tl);
        if (tl || !sh_id_valid(o->id)) {
            nerr++;
            if (err) {
                snprintf(key, sizeof key, "p%did", i);
                cJSON_AddStringToObject(err, key, "Laite-ID: 6–23 merkkiä (a–z, 0–9, - ja _)");
            }
        } else {
            for (int j = 0; j < i; j++) {
                if (strcasecmp(out[j].id, o->id) == 0) {
                    nerr++;
                    if (err) {
                        snprintf(key, sizeof key, "p%did", i);
                        cJSON_AddStringToObject(err, key, "Sama laite-ID on jo listalla");
                    }
                    break;
                }
            }
        }
        *count = i + 1;
    }
    return nerr;
}

/* ---- Handlers ------------------------------------------------------------------------------- */
static esp_err_t h_root(httpd_req_t *req)
{
    common_headers(req);
    httpd_resp_set_hdr(req, "Content-Security-Policy",
                       "default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; "
                       "connect-src 'self'; img-src data:; base-uri 'none'; form-action 'none'; "
                       "frame-ancestors 'none'");
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, (const char *)setup_html_start,
                           (ssize_t)(setup_html_end - setup_html_start - 1));
}

static esp_err_t h_favicon(httpd_req_t *req)
{
    httpd_resp_set_status(req, "204 No Content");
    return httpd_resp_send(req, NULL, 0);
}

static esp_err_t h_state(httpd_req_t *req)
{
    if (!authorize(req)) {
        return ESP_OK;
    }
    set_all_t *cur = calloc(1, sizeof *cur);
    if (!cur) {
        return send_error(req, "500 Internal Server Error", "memory");
    }
    set_load(set_nvs_backend(), cur);
    cJSON *o = cJSON_CreateObject();
    cJSON *plugs = cJSON_CreateArray();
    char mask[20];
    set_mask_secret(cur->net.sh_key, mask, sizeof mask);
    if (o && plugs) {
        cJSON_AddBoolToObject(o, "ok", true);
        cJSON_AddBoolToObject(o, "ap", s_ap);
        cJSON_AddStringToObject(o, "ssid", cur->net.ssid);
        cJSON_AddBoolToObject(o, "pass_set", cur->net.pass[0] != '\0');
        cJSON_AddStringToObject(o, "host", cur->net.sh_host);
        cJSON_AddStringToObject(o, "key_mask", mask);
        cJSON_AddNumberToObject(o, "max_plugs", PS_MAX_PLUGS);
        for (int i = 0; i < cur->plug_count && i < PS_MAX_PLUGS; i++) {
            cJSON *p = cJSON_CreateObject();
            if (!p) break;
            cJSON_AddStringToObject(p, "name", cur->plug[i].name);
            cJSON_AddStringToObject(p, "id", cur->plug[i].id);
            cJSON_AddItemToArray(plugs, p);
        }
        cJSON_AddItemToObject(o, "plugs", plugs);
        plugs = NULL;
    }
    cJSON_Delete(plugs);
    secure_free(cur, sizeof *cur);
    return send_json(req, "200 OK", o);
}

static esp_err_t h_scan(httpd_req_t *req)
{
    if (!authorize(req)) {
        return ESP_OK;
    }
    net_ap_info_t *list = calloc(MAX_SCAN, sizeof *list);
    if (!list) {
        return send_error(req, "500 Internal Server Error", "memory");
    }
    int n = 0;
    esp_err_t e = net_scan(list, MAX_SCAN, &n);
    if (e != ESP_OK) {   /* a connect attempt may be running: try once more */
        vTaskDelay(pdMS_TO_TICKS(1500));
        n = 0;
        e = net_scan(list, MAX_SCAN, &n);
    }
    if (e != ESP_OK) {
        free(list);
        return send_error(req, "503 Service Unavailable", "scan");
    }
    cJSON *o = cJSON_CreateObject();
    cJSON *arr = cJSON_CreateArray();
    if (o && arr) {
        cJSON_AddBoolToObject(o, "ok", true);
        for (int i = 0; i < n; i++) {
            if (list[i].ssid[0] == '\0') {
                continue;
            }
            cJSON *w = cJSON_CreateObject();
            if (!w) break;
            cJSON_AddStringToObject(w, "ssid", list[i].ssid);
            cJSON_AddNumberToObject(w, "rssi", list[i].rssi);
            cJSON_AddBoolToObject(w, "open", list[i].open);
            cJSON_AddItemToArray(arr, w);
        }
        cJSON_AddItemToObject(o, "nets", arr);
        arr = NULL;
    }
    cJSON_Delete(arr);
    free(list);
    return send_json(req, "200 OK", o);
}

/* ---- /api/test: runs as a background job; the page polls /api/test/result ---------------------
 * In AP mode the station first joins the entered Wi-Fi (net_sta_try, up to 15 s). The AP may move
 * to the router's channel, so the phone can lose the connection for a moment: that is why the POST
 * returns at once and the page polls the result (and simply keeps polling over network errors). */
#define TEST_WIFI_MS 15000

typedef struct {
    bool ap;
    char ssid[33];
    char pass[65];
    char host[SH_HOST_LEN];
    char key[SH_KEY_LEN + 1];
    char ids[PS_MAX_PLUGS][32];
    uint8_t ch[PS_MAX_PLUGS];
    int np;
} test_job_t;

static volatile int s_job;          /* 0 none, 1 running, 2 done */
static char *s_job_json;            /* result of the last job, owned here */

static void job_task(void *arg)
{
    test_job_t *j = arg;
    cJSON *o = cJSON_CreateObject();
    cJSON *arr = cJSON_CreateArray();
    cJSON *w = cJSON_CreateObject();
    sh_status_t st[PS_MAX_PLUGS];
    char err[64] = "";
    int http = 0;
    bool ok = false, wifi_ok = true;
    const char *wmsg = "";
    memset(st, 0, sizeof st);

    if (j->ap) {
        esp_err_t e = net_sta_try(j->ssid, j->pass, TEST_WIFI_MS);
        wifi_ok = (e == ESP_OK);
        if (e == ESP_ERR_NOT_FOUND) wmsg = "Verkkoa ei löydy";
        else if (e == ESP_ERR_INVALID_RESPONSE) wmsg = "Väärä salasana";
        else if (e == ESP_ERR_TIMEOUT) wmsg = "Ei IP-osoitetta (reititin ei antanut osoitetta)";
        else if (e != ESP_OK) wmsg = "Wi-Fi-yhteys epäonnistui";
        else wmsg = "Wi-Fi-yhteys toimii";
    }
    if (wifi_ok) {
        const char *ids[PS_MAX_PLUGS];
        for (int i = 0; i < j->np; i++) ids[i] = j->ids[i];
        ok = sh_cloud_get(j->host, j->key, ids, j->ch, j->np, st, &http, err, sizeof err) == ESP_OK;
    }
    if (j->ap) {
        net_sta_try_end();
    }
    if (o && arr && w) {
        cJSON_AddBoolToObject(w, "tested", j->ap);
        cJSON_AddBoolToObject(w, "ok", wifi_ok);
        cJSON_AddStringToObject(w, "msg", wmsg);
        cJSON_AddBoolToObject(o, "ok", wifi_ok && ok);
        cJSON_AddBoolToObject(o, "running", false);
        cJSON_AddStringToObject(o, "error", wifi_ok ? (ok ? "" : err) : "");
        cJSON_AddNumberToObject(o, "http", http);
        if (wifi_ok) {
            for (int i = 0; i < j->np; i++) {
                cJSON *p = cJSON_CreateObject();
                if (!p) break;
                cJSON_AddBoolToObject(p, "found", st[i].found);
                cJSON_AddBoolToObject(p, "online", st[i].found && st[i].online);
                cJSON_AddStringToObject(p, "model", st[i].found ? st[i].model : "");
                cJSON_AddStringToObject(p, "err", ok ? "" : err);
                cJSON_AddItemToArray(arr, p);
            }
        }
        cJSON_AddItemToObject(o, "wifi", w);
        cJSON_AddItemToObject(o, "plugs", arr);
        w = arr = NULL;
    }
    free(s_job_json);
    s_job_json = o ? cJSON_PrintUnformatted(o) : NULL;
    cJSON_Delete(o);
    cJSON_Delete(w);
    cJSON_Delete(arr);
    secure_free(j, sizeof *j);
    s_job = 2;
    vTaskDelete(NULL);
}

static esp_err_t h_test(httpd_req_t *req)
{
    if (!authorize(req)) {
        return ESP_OK;
    }
    cJSON *root = read_json_body(req);
    if (!root) {
        return ESP_OK;
    }
    if (s_job == 1) {
        cJSON_Delete(root);
        return send_error(req, "409 Conflict", "busy");
    }
    set_all_t *cur = calloc(1, sizeof *cur);
    plug_in_t *pl = calloc(PS_MAX_PLUGS, sizeof *pl);
    test_job_t *j = calloc(1, sizeof *j);
    char *kin = calloc(1, 400);
    char pass[96];
    if (!cur || !pl || !j || !kin) {
        cJSON_Delete(root);
        secure_free(cur, sizeof *cur);
        free(pl);
        secure_free(j, sizeof *j);
        secure_free(kin, 400);
        return send_error(req, "500 Internal Server Error", "memory");
    }
    set_load(set_nvs_backend(), cur);
    j->ap = s_ap;

    const char *fail = NULL;
    char raw[SH_HOST_LEN + 8], ssid[96];
    bool tl;
    int np = 0;
    get_str(root, "host", raw, sizeof raw, true, &tl);
    if (raw[0] == '\0') {
        copy_str(raw, sizeof raw, cur->net.sh_host);
    }
    if (tl || !sh_normalize_host(raw, j->host, sizeof j->host)) {
        fail = "Palvelimen nimi ei kelpaa";
    }
    get_str(root, "key", kin, 400, true, &tl);
    if (tl || strlen(kin) >= SH_KEY_LEN || !key_chars_ok(kin)) {
        if (!fail) fail = "Valtuutusavain ei kelpaa";
    } else if (kin[0]) {
        copy_str(j->key, sizeof j->key, kin);
    } else if (!fail && same_host(j->host, cur->net.sh_host)) {
        copy_str(j->key, sizeof j->key, cur->net.sh_key);   /* stored key only for the stored host */
    }
    if (!fail && j->key[0] == '\0') {
        fail = "Valtuutusavain puuttuu";
    }
    if (!fail && parse_plugs(root, pl, &np, NULL) != 0) {
        fail = "Pistorasian nimi tai laite-ID ei kelpaa";
    }
    if (!fail && np == 0) {
        fail = "Ei pistorasioita testattavaksi";
    }
    if (!fail && s_ap) {
        get_str(root, "ssid", ssid, sizeof ssid, false, &tl);
        get_str(root, "pass", pass, sizeof pass, false, &tl);
        if (tl || ssid[0] == '\0' || strlen(ssid) > 32) {
            fail = "Valitse Wi-Fi-verkko";
        } else if (pass[0] && (strlen(pass) < 8 || strlen(pass) > 63)) {
            fail = "Salasanan pituus on 8–63 merkkiä";
        } else {
            copy_str(j->ssid, sizeof j->ssid, ssid);
            if (pass[0]) {
                copy_str(j->pass, sizeof j->pass, pass);
            } else if (strcmp(ssid, cur->net.ssid) == 0) {
                copy_str(j->pass, sizeof j->pass, cur->net.pass);   /* same rule as save */
            }
        }
        memset(pass, 0, sizeof pass);
    }
    cJSON_Delete(root);

    esp_err_t ret;
    if (fail) {
        cJSON *o = cJSON_CreateObject();
        if (o) {
            cJSON_AddBoolToObject(o, "ok", false);
            cJSON_AddBoolToObject(o, "running", false);
            cJSON_AddStringToObject(o, "error", fail);
            cJSON_AddItemToObject(o, "plugs", cJSON_CreateArray());
        }
        secure_free(j, sizeof *j);
        ret = send_json(req, "200 OK", o);
    } else {
        j->np = np;
        for (int i = 0; i < np; i++) {
            copy_str(j->ids[i], sizeof j->ids[i], pl[i].id);
            j->ch[i] = 0;
            for (int k = 0; k < cur->plug_count && k < PS_MAX_PLUGS; k++) {
                if (strcasecmp(cur->plug[k].id, pl[i].id) == 0) j->ch[i] = cur->plug[k].channel;
            }
        }
        ESP_LOGI(TAG, "test started: %d plug(s)%s", np, s_ap ? ", with Wi-Fi" : "");
        s_job = 1;
        if (xTaskCreate(job_task, "setup_test", 12288, j, 4, NULL) != pdPASS) {
            s_job = 0;
            secure_free(j, sizeof *j);
            ret = send_error(req, "500 Internal Server Error", "memory");
        } else {
            ret = send_json_str(req, "200 OK", "{\"ok\":true,\"running\":true}");
        }
    }
    secure_free(cur, sizeof *cur);
    free(pl);
    secure_free(kin, 400);
    return ret;
}

static esp_err_t h_test_result(httpd_req_t *req)
{
    if (!authorize(req)) {
        return ESP_OK;
    }
    if (s_job == 1) {
        return send_json_str(req, "200 OK", "{\"ok\":true,\"running\":true}");
    }
    if (s_job == 2 && s_job_json) {
        return send_json_str(req, "200 OK", s_job_json);
    }
    return send_json_str(req, "200 OK", "{\"ok\":false,\"running\":false,\"error\":\"Testi epäonnistui\",\"plugs\":[]}");
}

static void restart_cb(void *arg)
{
    (void)arg;
    ESP_LOGW(TAG, "restarting after save");
    esp_restart();
}

static void add_err(cJSON *err, int *n, const char *k, const char *msg)
{
    cJSON_AddStringToObject(err, k, msg);
    (*n)++;
}

static esp_err_t h_save(httpd_req_t *req)
{
    if (!authorize(req)) {
        return ESP_OK;
    }
    if (s_saved) {
        return send_error(req, "409 Conflict", "saved");
    }
    cJSON *root = read_json_body(req);
    if (!root) {
        return ESP_OK;
    }
    set_all_t *cur = calloc(1, sizeof *cur);
    set_all_t *nw = calloc(1, sizeof *nw);
    plug_in_t *pl = calloc(PS_MAX_PLUGS, sizeof *pl);
    char *kin = calloc(1, 400);
    char *pin_ = calloc(1, 96);
    cJSON *err = cJSON_CreateObject();
    esp_err_t ret = ESP_OK;
    bool nvs_locked = false;
    if (!cur || !nw || !pl || !kin || !pin_ || !err) {
        ret = send_error(req, "500 Internal Server Error", "memory");
        goto done;
    }
    /* Held from the load to the save: the app task's set_save_plug_control (panel threshold change)
     * cannot interleave and be lost, nor write into a half-saved configuration. CPU work only. */
    set_nvs_lock();
    nvs_locked = true;
    set_load(set_nvs_backend(), cur);
    *nw = *cur;

    int nerr = 0, np = 0;
    bool tl;
    char ssid[96], raw[SH_HOST_LEN + 8];

    /* ssid: 1..32 bytes */
    get_str(root, "ssid", ssid, sizeof ssid, false, &tl);
    if (tl || ssid[0] == '\0' || strlen(ssid) > 32) {
        add_err(err, &nerr, "ssid", "Valitse verkko (nimi 1–32 merkkiä)");
    } else {
        copy_str(nw->net.ssid, sizeof nw->net.ssid, ssid);
    }

    /* password: empty = keep stored (same ssid) or open network (new ssid); else 8..63 bytes */
    get_str(root, "pass", pin_, 96, false, &tl);
    if (tl || (pin_[0] && (strlen(pin_) < 8 || strlen(pin_) > 63))) {
        add_err(err, &nerr, "pass", "Salasanan pituus on 8–63 merkkiä");
    } else if (pin_[0]) {
        copy_str(nw->net.pass, sizeof nw->net.pass, pin_);
    } else if (strcmp(nw->net.ssid, cur->net.ssid) != 0) {
        nw->net.pass[0] = '\0';
    }

    /* Shelly server */
    get_str(root, "host", raw, sizeof raw, true, &tl);
    bool host_ok = !tl && sh_normalize_host(raw, nw->net.sh_host, sizeof nw->net.sh_host);
    if (!host_ok) {
        add_err(err, &nerr, "host", "Palvelimen nimi ei kelpaa (esim. shelly-XX-eu.shelly.cloud)");
    }

    /* key: empty = keep stored, but only for the stored server (see same_host) */
    get_str(root, "key", kin, 400, true, &tl);
    if (tl || strlen(kin) >= SH_KEY_LEN || !key_chars_ok(kin)) {
        add_err(err, &nerr, "key", "Valtuutusavain ei kelpaa");
    } else if (kin[0]) {
        copy_str(nw->net.sh_key, sizeof nw->net.sh_key, kin);
    } else if (nw->net.sh_key[0] == '\0') {
        add_err(err, &nerr, "key", "Valtuutusavain puuttuu");
    } else if (host_ok && !same_host(nw->net.sh_host, cur->net.sh_host)) {
        memset(nw->net.sh_key, 0, sizeof nw->net.sh_key);
        add_err(err, &nerr, "key", "Palvelin vaihtui: anna valtuutusavain uudelleen");
    }

    /* plugs */
    nerr += parse_plugs(root, pl, &np, err);
    if (nerr == 0) {
        nw->plug_count = (uint8_t)np;
        memset(nw->plug, 0, sizeof nw->plug);
        for (int i = 0; i < np; i++) {
            set_plug_t *p = &nw->plug[i];
            int m = -1;
            for (int j = 0; j < cur->plug_count && j < PS_MAX_PLUGS; j++) {
                if (strcasecmp(cur->plug[j].id, pl[i].id) == 0) {
                    m = j;
                    break;
                }
            }
            if (m >= 0) {
                *p = cur->plug[m];       /* keeps channel, mode, thresholds */
            } else {
                set_plug_defaults(p, i);
            }
            copy_str(p->name, sizeof p->name, pl[i].name);
            copy_str(p->id, sizeof p->id, pl[i].id);
            if (!set_plug_valid(p)) {
                char key[16];
                snprintf(key, sizeof key, "p%did", i);
                add_err(err, &nerr, key, "Pistorasian tiedot eivät kelpaa");
            }
        }
    }
    if (nerr == 0 && !set_net_complete(&nw->net)) {
        add_err(err, &nerr, "key", "Valtuutusavain puuttuu");   /* safety net: ssid/host/key checked above */
    }
    if (nerr > 0) {
        set_nvs_unlock();   /* never hold the NVS lock while sending (a slow client blocks up to 10 s) */
        nvs_locked = false;
        cJSON *o = cJSON_CreateObject();
        if (o) {
            cJSON_AddBoolToObject(o, "ok", false);
            cJSON_AddStringToObject(o, "error", "validation");
            cJSON_AddItemToObject(o, "errors", err);
            err = NULL;
        }
        ret = send_json(req, "400 Bad Request", o);
        goto done;
    }

    /* Everything is validated above. Plugs first: if that write fails nothing has changed; the net
     * blob (the one that decides whether the panel can reach Wi-Fi and Shelly) is written last. */
    const set_backend_t *b = set_nvs_backend();
    ps_err_t pe = set_save_plugs(b, nw);
    if (pe == PS_OK) {
        pe = set_save_net(b, &nw->net);
    }
    if (pe != PS_OK) {
        set_nvs_unlock();
        nvs_locked = false;
        ESP_LOGE(TAG, "save failed (%d)", (int)pe);
        ret = send_error(req, "500 Internal Server Error", "save");
        goto done;
    }
    /* Saved: the lock stays held until the restart (RESTART_MS), so a panel threshold change in that
     * window cannot write the old plug list's index into the new plugs blob. Only NVS writers wait
     * (the app task, at most RESTART_MS); this task takes the recursive lock again without waiting. */
    nvs_locked = false;
    s_saved = true;
    ESP_LOGI(TAG, "settings saved (%d plug(s)), restarting", np);
    ret = send_json_str(req, "200 OK", "{\"ok\":true}");
    if (!s_restart_timer) {
        const esp_timer_create_args_t a = {.callback = restart_cb, .name = "setup_rst"};
        esp_timer_create(&a, &s_restart_timer);
    }
    if (s_restart_timer) {
        esp_timer_start_once(s_restart_timer, (uint64_t)RESTART_MS * 1000);
    } else {
        esp_restart();
    }

done:
    if (nvs_locked) {
        set_nvs_unlock();
    }
    cJSON_Delete(root);
    cJSON_Delete(err);
    secure_free(cur, sizeof *cur);
    secure_free(nw, sizeof *nw);
    free(pl);
    secure_free(kin, 400);
    secure_free(pin_, 96);
    return ret;
}

/* Captive portal: in AP mode every unknown request is redirected to the setup page. This covers
 * /generate_204, /hotspot-detect.html, /connecttest.txt, /ncsi.txt, /success.txt, ... */
static esp_err_t h_not_found(httpd_req_t *req, httpd_err_code_t err)
{
    (void)err;
    if (s_ap) {
        common_headers(req);
        httpd_resp_set_status(req, "302 Found");
        httpd_resp_set_hdr(req, "Location", PORTAL_URL);
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_sendstr(req, "Porssisahko setup: " PORTAL_URL);
    }
    common_headers(req);
    httpd_resp_set_status(req, "404 Not Found");
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_sendstr(req, "Not found");
}

/* ---- Start / stop ---------------------------------------------------------------------------- */
esp_err_t app_setup_start(bool ap_mode)
{
    if (s_httpd) {
        return ESP_OK;
    }
    /* The previous server may still be stopping (app_setup_stop is asynchronous) and holds port 80:
     * wait a little (normally < 200 ms), but never block the caller for long. */
    for (int waited = 0; s_stopping && waited < STOP_WAIT_MS; waited += 100) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    if (s_stopping) {
        ESP_LOGW(TAG, "previous setup server still stopping: not started");
        return ESP_ERR_INVALID_STATE;
    }
    s_ap = ap_mode;
    s_saved = false;
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.stack_size = 12288;          /* sh_cloud_get runs TLS inside the handler task */
    cfg.max_open_sockets = 4;
    cfg.max_uri_handlers = 10;
    cfg.lru_purge_enable = true;     /* a phone's captive-portal probes must not exhaust the sockets */
    cfg.recv_wait_timeout = 10;
    cfg.send_wait_timeout = 10;
    esp_err_t e = httpd_start(&s_httpd, &cfg);
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "httpd_start: %s", esp_err_to_name(e));
        s_httpd = NULL;
        return e;
    }
    static const httpd_uri_t uris[] = {
        {.uri = "/", .method = HTTP_GET, .handler = h_root},
        {.uri = "/favicon.ico", .method = HTTP_GET, .handler = h_favicon},
        {.uri = "/api/state", .method = HTTP_GET, .handler = h_state},
        {.uri = "/api/scan", .method = HTTP_GET, .handler = h_scan},
        {.uri = "/api/test", .method = HTTP_POST, .handler = h_test},
        {.uri = "/api/test/result", .method = HTTP_GET, .handler = h_test_result},
        {.uri = "/api/save", .method = HTTP_POST, .handler = h_save},
    };
    for (size_t i = 0; i < sizeof uris / sizeof uris[0]; i++) {
        e = httpd_register_uri_handler(s_httpd, &uris[i]);
        if (e != ESP_OK) {
            ESP_LOGE(TAG, "register %s: %s", uris[i].uri, esp_err_to_name(e));
            httpd_stop(s_httpd);
            s_httpd = NULL;
            return e;
        }
    }
    httpd_register_err_handler(s_httpd, HTTPD_404_NOT_FOUND, h_not_found);
    ESP_LOGI(TAG, "setup server started (%s)", ap_mode ? "AP, no PIN" : "STA, PIN required");
    return ESP_OK;
}

/* httpd_stop() sends a shutdown message and then busy-waits until the server task has left its
 * current handler. A handler can take a while (Wi-Fi scan, a slow body up to BODY_DEADLINE_MS), so
 * the wait runs in this short-lived helper task and never in the caller (the app task). */
static void stop_task(void *arg)
{
    httpd_stop((httpd_handle_t)arg);
    ESP_LOGI(TAG, "setup server stopped");
    s_stopping = false;
    vTaskDelete(NULL);
}

/* Asynchronous: the PIN is cleared at once (every /api call gets 403 from now on) and the server is
 * stopped by stop_task. Called from one task at a time (boot / the app task). While a stop runs,
 * app_setup_start() waits up to STOP_WAIT_MS and then fails with ESP_ERR_INVALID_STATE. */
void app_setup_stop(void)
{
    app_setup_set_pin(NULL, 0);
    httpd_handle_t h = s_httpd;
    if (!h) {
        return;
    }
    s_httpd = NULL;
    s_stopping = true;
    if (xTaskCreate(stop_task, "setup_stop", 4096, h, 5, NULL) != pdPASS) {
        httpd_stop(h);   /* no memory for the helper: stop here (bounded by the handler's own limits) */
        s_stopping = false;
        ESP_LOGI(TAG, "setup server stopped");
    }
}
