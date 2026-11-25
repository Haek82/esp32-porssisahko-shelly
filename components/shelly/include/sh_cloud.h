/**
 * @file sh_cloud.h
 * @brief Shelly Cloud Control API v2 client (target only, T5). Prefix sh_cloud_.
 * Built on net_https. All calls are serialised by an internal mutex and paced at least 1100 ms apart
 * (the cloud allows 1 request/second). The auth key and the URL are never logged: only host, path
 * and HTTP status.
 */
#pragma once
#include "esp_err.h"
#include "sh.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Read status of n (id, channel) pairs. out[i] belongs to ids[i] / ch[i]; ids are queried in chunks
 * of 10 distinct ids per request (each request is paced).
 * @param host        Shelly server, e.g. "shelly-310-eu.shelly.cloud" (normalised again internally)
 * @param key         auth key (never logged)
 * @param http_status last HTTP status (0 = no response); may be NULL
 * @param err         receives the Shelly error text ("UNAUTHORIZED: ...") or a short reason; may be NULL
 * @return ESP_OK when every chunk was answered with HTTP 200 and parsed. All out[] entries start as
 *         found=false / NAN; on failure the entries of the failed chunk and later ones stay that way.
 */
esp_err_t sh_cloud_get(const char *host, const char *key, const char *const *ids, const uint8_t *ch, int n,
                       sh_status_t *out, int *http_status, char *err, size_t errlen);

/** Switch one channel on/off. ESP_OK on HTTP 200. */
esp_err_t sh_cloud_set(const char *host, const char *key, const char *id, uint8_t ch, bool on,
                       int *http_status, char *err, size_t errlen);

#ifdef __cplusplus
}
#endif
