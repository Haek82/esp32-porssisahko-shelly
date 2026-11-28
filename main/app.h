/* app (T9) public interface, used by the UI (T7) and the setup server (T10).
 * Contract copy of docs/ARCHITECTURE.md section 5 "app (T9)": T9 implements app.c to this header
 * and may replace this file with the same declarations. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "ps_types.h"
#include "pr.h"
#include "ctl.h"
#include "sh.h"
#include "set.h"
#include "net.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    sh_status_t  st;         ps_time_ms_t st_at;   /* 0 = never read */
    ctl_state_t  ctl;        bool cmd_pending;    char err[48];
} app_plug_rt_t;

typedef struct {
    set_all_t    cfg;          /* secrets wiped: net.pass and net.sh_key are "" */
    char         key_mask[20]; /* set_mask_secret(sh_key): 4 bullets (12 B) + 4 chars + NUL */
    pr_store_t   prices;       ps_utc_t prices_at;  char price_err[48];
    app_plug_rt_t plug[PS_MAX_PLUGS];
    net_state_t  net;          char ip[16];  int8_t rssi;
    bool         shelly_ok;    char shelly_err[48];
    bool         time_valid;   ps_utc_t now;        /* UTC */
    bool         setup_mode;   char ap_ssid[33];  char ap_pass[12];   /* shown on screen only */
    char         pin[8];       ps_time_ms_t pin_until;                 /* STA setup page PIN, "" = closed */
} app_snapshot_t;

void app_get_snapshot(app_snapshot_t *out);                 /* about 6 KB; caller buffer in PSRAM */
void app_plug_switch(int i, bool on);                       /* manual switch (both modes) */
void app_plug_set_control(int i, ctl_mode_t m, ctl_thr_t t);/* save to NVS + re-evaluate */
void app_set_ui_page(uint8_t page);
void app_set_display(const set_disp_t *d);   /* night mode: validate, show at once, save to NVS (blob "disp") */
void app_setup_page_open(void);   /* STA: new 6-digit PIN valid 10 min, start web server */
void app_setup_page_close(void);
void app_enter_setup_mode(void);  /* restart into SoftAP setup mode */
void app_restart(void);

#ifdef __cplusplus
}
#endif
