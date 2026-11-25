/**
 * @file sh.h
 * @brief Shelly Cloud Control API v2 helpers (pure C, T5).
 * Docs: https://shelly-api-docs.shelly.cloud/cloud-control-api/communication-v2/
 *  - POST https://<host>/v2/devices/api/get?auth_key=<key>
 *      body {"ids":[...],"select":["status","settings"]}
 *      -> JSON array of {"id","type","code","gen","online":0|1,"status":{...},"settings":{...}}
 *  - POST https://<host>/v2/devices/api/set/switch?auth_key=<key>
 *      body {"id":"..","channel":0,"on":true} -> 200, empty body.
 *  - Errors: {"error":"DEVICE_OFFLINE"|"UNAUTHORIZED"|..., "data":{"messages":[..]}}
 *  - 1 request/second limit (enforced by the platform client sh_cloud.h).
 * Status shapes: Gen2+/Gen3 "switch:N" {output, apower, voltage, current, aenergy.total (Wh),
 * temperature.tC}; Gen1 relays[N].ison + meters[N].power/.total (watt-minutes) + tmp.tC.
 * Name: settings.sys.device.name (Gen2+) or settings.name (Gen1). Model: "code".
 */
#pragma once
#include "ps_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SH_ID_LEN   24
#define SH_HOST_LEN 96
#define SH_KEY_LEN  256

typedef struct {
    bool  found;     /**< id present in the response (on this account) */
    bool  online;
    bool  on;        /**< relay / switch output */
    float power_w;   /**< NAN when unknown (also for the fields below) */
    float voltage_v;
    float current_a;
    float energy_wh;
    float temp_c;
    char  model[24]; /**< e.g. "S3PL-20112EU" */
    char  name[32];  /**< name set in the Shelly app, may be empty */
} sh_status_t;

/** Parse a /v2/devices/api/get response. out[i] belongs to ids[i] / channels[i]. */
ps_err_t sh_parse_get(const char *json, size_t len, const char *const *ids, const uint8_t *channels,
                      int n, sh_status_t *out);
/** {"error":"X","data":{"messages":["m"]}} -> "X: m". False if the body has no error field. */
bool sh_parse_error(const char *json, size_t len, char *buf, size_t buflen);

/** Request bodies. Return length written, or -1 if buf is too small / bad input. */
int sh_build_get_body(char *buf, size_t cap, const char *const *ids, int n);
int sh_build_set_body(char *buf, size_t cap, const char *id, uint8_t channel, bool on);

/** " https://shelly-310-eu.shelly.cloud/ " -> "shelly-310-eu.shelly.cloud". False if not a host name. */
bool sh_normalize_host(const char *in, char *out, size_t cap);
/** Device id sanity check: 6..23 chars of [0-9a-zA-Z_-]. */
bool sh_id_valid(const char *id);

#ifdef __cplusplus
}
#endif
