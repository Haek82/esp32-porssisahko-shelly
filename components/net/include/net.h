/**
 * @file net.h
 * @brief Wi-Fi, time and HTTPS for the panel (target only, T8). Prefix net_.
 * Unlike nav-display's duty-cycle netsta, the station stays connected (plug polling every 10 s).
 * Credentials are never logged; the IDF "wifi" log tag is set to WARN (it prints the SSID at INFO).
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { NET_OFF = 0, NET_CONNECTING, NET_CONNECTED, NET_AP } net_state_t;

typedef struct {
    char   ssid[33];
    int8_t rssi;
    bool   open; /**< no password */
} net_ap_info_t;

/** esp_netif, default event loop, esp_wifi_init. Call once. */
esp_err_t net_init(void);

/** Station mode: connect and keep reconnecting (backoff 1 s .. 30 s). Starts SNTP after the first IP. */
esp_err_t net_sta_start(const char *ssid, const char *pass);
net_state_t net_state(void);
bool      net_ip(char *buf, size_t cap); /**< false when no IP */
int8_t    net_rssi(void);                /**< 0 when not connected */
uint32_t  net_offline_ms(void);          /**< ms since the station lost (or never had) its IP; 0 when connected */

/**
 * Setup mode: SoftAP "Porssi-Setup-XXXX" (last 2 MAC bytes), WPA2, 8-digit random password,
 * 192.168.4.1, channel 6, max 2 clients, plus a DNS server answering every name with 192.168.4.1
 * (captive portal). AP+STA so net_scan works.
 */
esp_err_t net_ap_start(char *ssid_out, size_t ssid_cap, char *pass_out, size_t pass_cap);

/**
 * Setup mode only (after net_ap_start): connect the station half to ssid/pass while the AP stays
 * up, so the setup page can test Wi-Fi + Shelly Cloud before saving. Blocks until an IP is
 * obtained or timeout_ms. ESP_OK = got IP (station stays connected until net_sta_try_end or the
 * next net_sta_try); ESP_ERR_NOT_FOUND = network not seen; ESP_ERR_INVALID_RESPONSE = wrong
 * password / auth failed; ESP_ERR_TIMEOUT = associated but no IP. No automatic reconnect.
 * The AP may move to the router's channel (phones normally follow).
 */
esp_err_t net_sta_try(const char *ssid, const char *pass, int timeout_ms);
void      net_sta_try_end(void);

/** Blocking scan (about 3 s), strongest first, duplicates merged. Works in STA and AP mode. */
esp_err_t net_scan(net_ap_info_t *out, int max, int *count);

/** True once the clock is set: by SNTP (pool.ntp.org, time.google.com) or by net_time_set_fallback.
 *  TZ is set by the app. */
bool net_time_valid(void);
/** True once SNTP itself has synced (net_time_valid may already be true through the fallback). */
bool net_time_sntp(void);
/**
 * Fallback clock source while SNTP has not synced (e.g. NTP blocked by the router): set the system
 * clock to utc_s (UTC seconds, e.g. from an HTTP "Date" header) and make net_time_valid() true.
 * The clock is only stepped when it differs by 2 s or more (the header has 1 s resolution).
 * A later SNTP sync overrides it. ESP_ERR_INVALID_STATE once SNTP has synced (nothing changed),
 * ESP_ERR_INVALID_ARG for a time before 2024, ESP_FAIL if settimeofday fails.
 */
esp_err_t net_time_set_fallback(int64_t utc_s);

typedef struct {
    int    status;    /**< HTTP status, 0 if no response */
    size_t len;       /**< body bytes stored in resp (always NUL-terminated) */
    bool   truncated; /**< body did not fit */
    char   date[40];  /**< response "Date" header as sent (e.g. "Sat, 28 Nov 2026 19:43:12 GMT"), "" if none or too long */
} net_http_result_t;

/**
 * Blocking HTTPS request with the IDF certificate bundle. body may be NULL (GET).
 * resp is caller-owned (put big buffers in PSRAM). The URL is never logged in full
 * (it may hold the Shelly auth key): only the host and path up to '?'.
 * Redirects are not followed (a 3xx is returned as the status): a request carrying the Shelly key
 * is never re-sent to another URL.
 */
esp_err_t net_https(const char *method, const char *url, const char *content_type, const char *body,
                    char *resp, size_t resp_cap, net_http_result_t *res, int timeout_ms);

#ifdef __cplusplus
}
#endif
