/**
 * @file set.h
 * @brief Settings model (pure C, T6) with a key/value backend: RAM on the host,
 * NVS on the target (set_nvs.h). Secrets (Wi-Fi password, Shelly auth key) are never logged,
 * never returned to the web page (only set_mask_secret output) and never printed by tests.
 */
#pragma once
#include "ps_types.h"
#include "ctl.h"
#include "sh.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SET_NAME_LEN 32

typedef struct {
    char       name[SET_NAME_LEN]; /**< shown on the panel, e.g. "Pistorasia 1" */
    char       id[SH_ID_LEN];      /**< Shelly device id */
    uint8_t    channel;            /**< switch channel, normally 0 */
    ctl_mode_t mode;
    ctl_thr_t  thr;
} set_plug_t;

typedef struct {
    char ssid[33];
    char pass[65];              /**< secret */
    char sh_host[SH_HOST_LEN];  /**< normalized host, e.g. shelly-310-eu.shelly.cloud */
    char sh_key[SH_KEY_LEN];    /**< secret */
} set_net_t;

/** Night mode: the backlight goes off after 60 s idle while local time is in [off_min, on_min). */
typedef struct {
    bool     night;    /**< night mode enabled */
    uint16_t off_min;  /**< screen off from, minutes of the day, multiple of 15 (0..1425) */
    uint16_t on_min;   /**< screen on again at, minutes of the day, multiple of 15 (0..1425) */
} set_disp_t;

typedef struct {
    set_net_t  net;
    uint8_t    plug_count;               /**< 0..PS_MAX_PLUGS */
    set_plug_t plug[PS_MAX_PLUGS];
    uint8_t    ui_page;                  /**< last tab, restored at boot */
    set_disp_t disp;                     /**< display night mode (blob "disp"); keep at the end */
} set_all_t;

/** Defaults: empty network, no plugs, plug template thresholds 10.0 / 20.0 c, AUTO. */
void set_defaults(set_all_t *s);
void set_plug_defaults(set_plug_t *p, int index); /**< name "Pistorasia <index+1>" */
bool set_net_complete(const set_net_t *n);        /**< ssid, host and key present */
bool set_plug_valid(const set_plug_t *p);         /**< id valid, name non-empty, thresholds valid */

typedef struct {
    ps_err_t (*get)(void *ctx, const char *key, void *buf, size_t *len); /**< PS_ERR_NOT_FOUND if missing */
    ps_err_t (*put)(void *ctx, const char *key, const void *buf, size_t len);
    ps_err_t (*erase_all)(void *ctx);
    void *ctx;
} set_backend_t;

/** Missing or malformed keys fall back to defaults for that part (never fails on content). */
ps_err_t set_load(const set_backend_t *b, set_all_t *s);
ps_err_t set_save_net(const set_backend_t *b, const set_net_t *n);
ps_err_t set_save_plugs(const set_backend_t *b, const set_all_t *s); /**< count + all plugs */
ps_err_t set_save_plug_control(const set_backend_t *b, int i, ctl_mode_t mode, const ctl_thr_t *thr);
ps_err_t set_save_ui_page(const set_backend_t *b, uint8_t page);
/** Rejects (PS_ERR_ARG) values that fail set_disp_valid. */
ps_err_t set_save_disp(const set_backend_t *b, const set_disp_t *d);
/** off_min/on_min must be multiples of 15 in 0..1425. */
bool set_disp_valid(const set_disp_t *d);
/**
 * True when night mode is enabled and minute_of_day (local, 0..1439) is inside [off_min, on_min).
 * The window may wrap past midnight; off_min == on_min means never.
 */
bool set_disp_is_night(const set_disp_t *d, int minute_of_day);
ps_err_t set_factory_reset(const set_backend_t *b);

/** "abcdef...3f9c" -> "••••3f9c" (UTF-8 bullets + last 4 chars); "" when not set. */
void set_mask_secret(const char *secret, char *out, size_t cap);

#ifdef __cplusplus
}
#endif
