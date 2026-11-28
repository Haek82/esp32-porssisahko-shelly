/* app (T9) internals shared by main.c, app.c (state, lock, UI commands) and app_task.c (the app
 * task: prices, plug polling, controller). Not used by the UI or the setup server. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#include "app.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Timing (ms) ------------------------------------------------------------------------- */
#define APP_PRICE_OK_MS      (60 * 60 * 1000)  /* price fetch after a success */
#define APP_PRICE_RETRY_MS   (5 * 60 * 1000)   /* ... and after a failure */
#define APP_POLL_MS          10000             /* plug status */
#define APP_TICK_MS          15000             /* controller */
#define APP_OFFLINE_LOG_MS   120000            /* no IP this long in STA mode -> log a reminder every 10 min
                                                  (setup mode is never entered by itself) */
#define APP_PAGE_SAVE_MS     30000             /* ui_page NVS write at most this often */
#define APP_PIN_VALID_MS     (10 * 60 * 1000)  /* STA setup page PIN */
#define APP_HEAP_LOG_MS      (10 * 60 * 1000)

/* ---- Boot (main.c) ----------------------------------------------------------------------- */
/** True once after app_enter_setup_mode() restarted the panel (RTC flag). */
bool app_boot_take_setup_flag(void);
/** Create the lock, the command queue and the state (secrets are not copied into it). Call
 *  before ui_start; the UI may call app_get_snapshot right after. */
esp_err_t app_init(const set_all_t *cfg, bool setup_mode);
/** Setup mode: SoftAP name and password for the setup screen (never logged). */
void app_set_ap_info(const char *ssid, const char *pass);
/** Start the app task (core 0). `net` gives the Shelly host and key (copied; the caller may wipe it). */
esp_err_t app_start(const set_net_t *net);
/** One log line: internal and PSRAM heap, app task stack headroom. */
void app_log_heap(const char *when);

/* ---- Shared state (app.c owns it; app_task.c uses it under the lock) ----------------------- */
typedef enum {
    APP_CMD_SWITCH = 1,  /* plug, on */
    APP_CMD_SAVE_CTL,    /* plug: write mode + thresholds of cfg.plug[plug] to NVS, re-evaluate */
    APP_CMD_SAVE_DISP,   /* write cfg.disp to NVS and log it */
    APP_CMD_PIN_OPEN,    /* PIN already in the state: hand it to app_setup and start the server */
    APP_CMD_PIN_CLOSE,
    APP_CMD_SETUP_MODE,
    APP_CMD_RESTART,
} app_cmd_type_t;

typedef struct {
    uint8_t type;
    int8_t  plug;
    bool    on;
} app_cmd_t;

typedef struct {
    app_snapshot_t pub;                       /* copied by app_get_snapshot; never holds secrets */
    char     cmd_err[PS_MAX_PLUGS][48];       /* last failed switch / save, "" = none */
    char     poll_err[PS_MAX_PLUGS][48];      /* last poll failure / "not found", "" = none */
    uint8_t  pending[PS_MAX_PLUGS];           /* queued or running switch commands */
    uint32_t gen[PS_MAX_PLUGS];               /* +1 on every mode/threshold change */
    bool     adopt_on_price[PS_MAX_PLUGS];    /* manual switch in AUTO before any decisive price */
} app_state_t;

void         app_lock(void);
void         app_unlock(void);
app_state_t *app_state(void);                 /* only with app_lock held */
QueueHandle_t app_queue(void);
/** pub.plug[i].err = cmd_err, else poll_err; pub.plug[i].cmd_pending from pending. Lock held. */
void         app_compose_plug(int i);
/** Set the RTC flag and restart (does not return). */
void         app_restart_into_setup(void);
/** Clear the RTC flag and restart (does not return). */
void         app_restart_normal(void);

#ifdef __cplusplus
}
#endif
