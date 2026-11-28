/**
 * @file sh_cloud.c
 * @brief Shelly Cloud Control API v2 client on top of net_https.
 */
#include "sh_cloud.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "net.h"

static const char *TAG = "sh_cloud";

#define SH_MIN_GAP_MS 1100
#define SH_RESP_CAP   (32 * 1024)
#define SH_TIMEOUT_MS 15000
#define SH_CHUNK      10
#define SH_BODY_CAP   768

static StaticSemaphore_t s_mutex_buf;
static SemaphoreHandle_t s_mutex;
static portMUX_TYPE      s_init_lock = portMUX_INITIALIZER_UNLOCKED;
static char             *s_resp;        /* 32 KB, allocated once (PSRAM) */
static int64_t           s_last_end_us; /* esp_timer time at the end of the previous call; 0 = none yet */

static void set_err(char *err, size_t errlen, const char *msg)
{
    if (err && errlen) {
        snprintf(err, errlen, "%s", msg);
    }
}

static SemaphoreHandle_t get_mutex(void)
{
    portENTER_CRITICAL(&s_init_lock);
    if (!s_mutex) {
        s_mutex = xSemaphoreCreateMutexStatic(&s_mutex_buf);
    }
    portEXIT_CRITICAL(&s_init_lock);
    return s_mutex;
}

/** Percent-encode everything except RFC 3986 unreserved characters. False if dst is too small. */
static bool url_encode(const char *src, char *dst, size_t cap)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t o = 0;
    for (const unsigned char *p = (const unsigned char *)src; *p; p++) {
        bool plain = (*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') ||
                     *p == '-' || *p == '_' || *p == '.' || *p == '~';
        if (plain) {
            if (o + 1 >= cap) {
                return false;
            }
            dst[o++] = (char)*p;
        } else {
            if (o + 3 >= cap) {
                return false;
            }
            dst[o++] = '%';
            dst[o++] = hex[*p >> 4];
            dst[o++] = hex[*p & 15];
        }
    }
    if (o >= cap) {
        return false;
    }
    dst[o] = '\0';
    return true;
}

/**
 * One paced POST. Caller holds the mutex. On ESP_OK the HTTP status is 200 and the body is in s_resp
 * (resp_len bytes). Otherwise err is filled.
 */
static esp_err_t call(const char *host_in, const char *key, const char *path, const char *body, size_t *resp_len,
                      int *http_status, char *err, size_t errlen)
{
    *resp_len = 0;
    char host[SH_HOST_LEN];
    if (!host_in || !sh_normalize_host(host_in, host, sizeof(host))) {
        set_err(err, errlen, "Bad Shelly server");
        return ESP_ERR_INVALID_ARG;
    }
    if (!key || !*key) {
        set_err(err, errlen, "Missing auth key");
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_resp) {
        s_resp = heap_caps_malloc(SH_RESP_CAP, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_resp) {
            s_resp = heap_caps_malloc(SH_RESP_CAP, MALLOC_CAP_8BIT);
        }
        if (!s_resp) {
            set_err(err, errlen, "Out of memory");
            return ESP_ERR_NO_MEM;
        }
    }

    /* "https://" + host + path + "?auth_key=" + encoded key (worst case 3x) */
    size_t url_cap = 8 + strlen(host) + strlen(path) + 10 + strlen(key) * 3 + 1;
    char *url = malloc(url_cap);
    if (!url) {
        set_err(err, errlen, "Out of memory");
        return ESP_ERR_NO_MEM;
    }
    int n = snprintf(url, url_cap, "https://%s%s?auth_key=", host, path);
    if (n < 0 || !url_encode(key, url + n, url_cap - (size_t)n)) {
        memset(url, 0, url_cap);
        free(url);
        set_err(err, errlen, "Bad auth key");
        return ESP_ERR_INVALID_ARG;
    }

    /* pacing: at least SH_MIN_GAP_MS between the end of the previous call and this start */
    if (s_last_end_us) {
        int64_t wait_ms = SH_MIN_GAP_MS - (esp_timer_get_time() - s_last_end_us) / 1000;
        if (wait_ms > 0) {
            vTaskDelay(pdMS_TO_TICKS(wait_ms) + 1);
        }
    }

    net_http_result_t res = { 0 };
    s_resp[0] = '\0';
    esp_err_t e = net_https("POST", url, "application/json", body, s_resp, SH_RESP_CAP, &res, SH_TIMEOUT_MS);
    s_last_end_us = esp_timer_get_time();
    memset(url, 0, url_cap); /* the URL holds the key */
    free(url);

    *http_status = res.status;
    /* every 10 s while polling: only problems are worth a line at the default level */
    if (e != ESP_OK || res.status != 200) {
        ESP_LOGW(TAG, "POST %s%s -> %d (%u bytes)%s%s", host, path, res.status, (unsigned)res.len,
                 e != ESP_OK ? ", " : "", e != ESP_OK ? esp_err_to_name(e) : "");
    } else {
        ESP_LOGD(TAG, "POST %s%s -> %d (%u bytes)", host, path, res.status, (unsigned)res.len);
    }

    if (e != ESP_OK) {
        char msg[48];
        snprintf(msg, sizeof(msg), "Network: %s", esp_err_to_name(e));
        set_err(err, errlen, msg);
        return e;
    }
    if (res.truncated) {
        set_err(err, errlen, "Response too large");
        return ESP_ERR_NO_MEM;
    }
    *resp_len = res.len;
    if (res.status != 200) {
        char msg[96];
        if (!sh_parse_error(s_resp, res.len, msg, sizeof(msg))) {
            if (res.status == 401) {
                snprintf(msg, sizeof(msg), "UNAUTHORIZED");
            } else {
                snprintf(msg, sizeof(msg), "HTTP %d", res.status);
            }
        }
        set_err(err, errlen, msg);
        return ESP_FAIL;
    }
    return ESP_OK;
}

static void reset_out(sh_status_t *o)
{
    memset(o, 0, sizeof(*o));
    o->power_w = o->voltage_v = o->current_a = o->energy_wh = o->temp_c = NAN;
}

esp_err_t sh_cloud_get(const char *host, const char *key, const char *const *ids, const uint8_t *ch, int n,
                       sh_status_t *out, int *http_status, char *err, size_t errlen)
{
    int status_dummy;
    if (!http_status) {
        http_status = &status_dummy;
    }
    *http_status = 0;
    if (err && errlen) {
        err[0] = '\0';
    }
    if (!ids || !ch || !out || n < 0) {
        return ESP_ERR_INVALID_ARG;
    }
    for (int i = 0; i < n; i++) {
        reset_out(&out[i]);
    }

    SemaphoreHandle_t mtx = get_mutex();
    xSemaphoreTake(mtx, portMAX_DELAY);
    esp_err_t ret = ESP_OK;
    int start = 0;
    while (start < n && ret == ESP_OK) {
        /* chunk = consecutive entries covering at most SH_CHUNK distinct ids */
        const char *uniq[SH_CHUNK];
        int nu = 0;
        int end = start;
        while (end < n) {
            if (!ids[end]) {
                ret = ESP_ERR_INVALID_ARG;
                break;
            }
            bool known = false;
            for (int k = 0; k < nu; k++) {
                if (strcmp(uniq[k], ids[end]) == 0) {
                    known = true;
                    break;
                }
            }
            if (!known) {
                if (nu == SH_CHUNK) {
                    break;
                }
                uniq[nu++] = ids[end];
            }
            end++;
        }
        char body[SH_BODY_CAP];
        if (ret != ESP_OK || sh_build_get_body(body, sizeof(body), uniq, nu) < 0) {
            set_err(err, errlen, "Bad id");
            ret = ESP_ERR_INVALID_ARG;
            break;
        }
        size_t len = 0;
        ret = call(host, key, "/v2/devices/api/get", body, &len, http_status, err, errlen);
        if (ret != ESP_OK) {
            break;
        }
        if (sh_parse_get(s_resp, len, ids + start, ch + start, end - start, out + start) != PS_OK) {
            set_err(err, errlen, "Bad response from Shelly");
            ret = ESP_FAIL;
            break;
        }
        start = end;
    }
    xSemaphoreGive(mtx);
    return ret;
}

esp_err_t sh_cloud_set(const char *host, const char *key, const char *id, uint8_t ch, bool on,
                       int *http_status, char *err, size_t errlen)
{
    int status_dummy;
    if (!http_status) {
        http_status = &status_dummy;
    }
    *http_status = 0;
    if (err && errlen) {
        err[0] = '\0';
    }
    char body[SH_BODY_CAP / 2];
    if (!id || sh_build_set_body(body, sizeof(body), id, ch, on) < 0) {
        set_err(err, errlen, "Bad id");
        return ESP_ERR_INVALID_ARG;
    }
    SemaphoreHandle_t mtx = get_mutex();
    xSemaphoreTake(mtx, portMAX_DELAY);
    size_t len = 0;
    esp_err_t ret = call(host, key, "/v2/devices/api/set/switch", body, &len, http_status, err, errlen);
    xSemaphoreGive(mtx);
    return ret;
}
