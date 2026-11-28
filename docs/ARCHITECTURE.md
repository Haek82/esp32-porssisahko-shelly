# Architecture

Pörssisähkö panel with Shelly plug control on the Waveshare ESP32-S3-Touch-LCD-7B (1024×600, GT911 touch).
Owned by the orchestrator (T00). Agents follow this document. If something here is wrong or missing, report it in the hand-back; do not work around it.

**What it does:** shows Finnish 15-minute spot prices (today + tomorrow) and switches up to 4 Shelly plugs through Shelly Cloud: AUTO (two price thresholds with hysteresis) or KÄSI (manual). Wi-Fi, Shelly server, auth key and plug ids are entered at runtime on a setup web page. Approved UI: [`ui-mockup.html`](ui-mockup.html) (layout B: tabs Hinnat / Pistorasiat / Asetukset, setup-mode screen, phone setup page). Finnish UI text, exactly as in the mockup.

**Reference project (copy and adapt, do not link):** `%USERPROFILE%\esp32\esp32-nav-display` (ESP-IDF 5.5.4, C, LVGL 9.4, same board). Read its `docs/ARCHITECTURE.md` and `docs/BUILD.md`. Never edit files in that project. Never read its `.env`.
**Behaviour reference for control and Shelly:** `%USERPROFILE%\dev\shelly_poc` (Node prototype: `control.js`, `shelly.js`). Never read its `.env`.

## 1. Layout and ownership

```
esp32-porssisahko-shelly/
├── CMakeLists.txt, version.txt                 T00
├── sdkconfig.defaults, partitions.csv          T2 (bring-up), later changes via T00
├── tools/build.ps1, tools/test.ps1             T00 (copied from nav)
├── test/host/                                  T00 (harness: gcc + Unity + cJSON from IDF)
├── components/
│   ├── common/     ps_types.h, ps_port.h        T00 only
│   ├── board/      LCD, touch, backlight, IO expander, self-test   T2   (copied from nav, trimmed)
│   ├── prices/     pr.h  store + JSON parse                         T3   (pure C)
│   ├── control/    ctl.h thresholds, plan, next switch              T4   (pure C)
│   ├── shelly/     sh.h  parse/build (pure) + sh_cloud.h client     T5   (pure + target)
│   ├── settings/   set.h model (pure) + set_nvs.h NVS backend       T6
│   └── net/        net.h Wi-Fi STA/AP, scan, SNTP, HTTPS           T8   (target only)
├── main/
│   ├── main.c, app*.c/h   tasks, state, controller loop            T9
│   ├── app_setup.c, web/setup.html   setup web server + page       T10
│   └── ui/  ui_core.c, ui_theme.c, fonts/  LVGL port + fonts       T2
│            ui_page_*.c, ui_frame.c       pages + tab bar           T7
├── test/target/<task>/   throwaway compile-check IDF projects       each task its own
└── docs/  ARCHITECTURE.md, TASKS.md (T00), BUILD.md, USER_GUIDE.md (T11)
```

`main/main.c` and `main/CMakeLists.txt`: T2 writes a bring-up version (board self-test option + LVGL test screen; CMakeLists globs `ui/ui_page_*.c` like nav so page tasks never edit it). T9 takes them over in wave 3.

**Compile checks for target-only code before `main` is ready:** make a minimal IDF project in `test/target/<task>/` (`CMakeLists.txt` with `set(EXTRA_COMPONENT_DIRS ../../../components)`, a `main` that calls your API, `sdkconfig.defaults` that includes the project one) and build it with its own `-B` folder. These folders are not part of the firmware.

**Ownership rule:** a task edits only its own directories plus its own `README.md`. `components/common/` and the public headers listed in §5 are changed only by T00; ask in the hand-back. Never edit another task's files, even to fix a build: report it.

## 2. Coding rules (as nav-display)

- C11. Host: `-Wall -Wextra -Werror`. Target builds must be warning-free.
- Prefixes: `ps_` common, `brd_` board, `pr_` prices, `ctl_` control, `sh_` shelly, `set_` settings, `net_` net, `app_` main, `ui_` ui.
- **Pure C components** (prices, control, shelly parse, settings model) include only the C library, `common`, cJSON (`cJSON.h`) and other pure headers. No ESP-IDF, FreeRTOS or LVGL headers. Time comes in as a parameter (`ps_utc_t now`).
- No `malloc` in pure code except inside cJSON parsing (freed before return). Fixed-size tables.
- Pure code returns `ps_err_t`; platform code returns `esp_err_t`.
- Public API in `include/`, internals in `src/`, Doxygen-style comments.
- **Text encoding:** all sources are UTF-8. Finnish UI strings (ä, ö, å, –, ≤, ≥) are written as plain UTF-8 characters; `tools\test.ps1` fails on double-encoded text (e.g. `NÃ¤yttÃ¶`). PowerShell scripts stay ASCII-only (PowerShell 5.1 reads them as ANSI).
- **Secrets** (Wi-Fi password, Shelly auth key, the setup PIN) are never logged, never sent back to a browser, never printed by tests. URLs with `auth_key=` are never logged.

## 3. Builds and tests

- ESP-IDF **v5.5.4** at `C:\esp\v5.5.4\esp-idf` only (never v6.0). Build: `powershell -ExecutionPolicy Bypass -File tools\build.ps1` from Windows PowerShell 5.1 (not Git Bash). It loads `C:\Espressif\tools\Microsoft.v5.5.4.PowerShell_profile.ps1`.
- **Parallel builds:** several agents build at the same time. Never use the shared `build\` folder: build into your own folder, e.g. `idf.py -B build-t2 -D SDKCONFIG=build-t2/sdkconfig build` after loading the profile (copy the profile/xtensa PATH lines from `tools\build.ps1`). Only T00 uses `build\`.
- Host tests: `powershell -ExecutionPolicy Bypass -File tools\test.ps1 [-Filter <regex>]`. Every pure component has `host_sources.cmake` (`HOST_SOURCES`, `HOST_INCLUDES`, relative paths) and tests in `components/<comp>/test/host/test_*.c` (own `main()` with Unity). cJSON is linked for everyone. Parallel agents: configure your own build dir: `cmake -S test/host -B test/host/build-<task> -G Ninja -DCMAKE_C_COMPILER=gcc` (PATH as in `tools\test.ps1`), then `cmake --build` and `ctest --test-dir ... -R <comp>`.
- A component still being written is skipped by the harness when a listed source is missing.
- Flashing and serial monitor: only T00 / the owner (board on the CH343 UART port). Agents do not flash.

## 4. Runtime design

```
             ┌──────────── app task (core 0, 8 KB) ─────────────┐
 SNTP ─► clock│ every 1 h (retry 5 min): GET prices → pr_store   │
             │ every 10 s: sh_cloud_get(all plugs) → status     │ ──► app state (app_lock)
             │ every 15 s + on change: ctl_evaluate per plug     │       ▲          │
             │   → sh_cloud_set → ctl_command_done               │       │ commands │ snapshot copy
             └───────────────────────────────────────────────────┘       │          ▼
                                       UI task (LVGL, core 1) ── app_plug_switch / app_plug_set_control ...
```

- One **app task** does all network I/O in order (Shelly allows 1 req/s; `sh_cloud` paces calls ≥ 1100 ms). UI calls never block: they post to a queue.
- `app_lock` (FreeRTOS mutex) guards the app state. The UI copies a snapshot (`app_get_snapshot`) and never holds the lock while drawing. Lock order: `app_lock` is a leaf. No network call while holding it.
- Time zone `EET-2EEST,M3.5.0/3,M10.5.0/4`. Before the clock is valid, prices are fetched but the controller does nothing and the UI shows "Haetaan aikaa…". Clock fallback (T14): while SNTP has not synced, the app sets the clock from the price API's HTTP `Date` header (`pr_parse_http_date` + `net_time_set_fallback`, one log line "time set from HTTP Date header"); SNTP overrides it when it syncs.
- **No price / no clock (owner decision):** AUTO plugs keep their state (no forced switching); the plug card shows "AUTO keskeytetty: ei kelloa" / "AUTO keskeytetty: ei hintaa" instead of the next switch. When the station loses Wi-Fi, every plug is marked offline with "Ei Wi-Fi-yhteyttä" until the next successful poll.
- The splash gives up after 90 s in every case (also with 0 plugs), so Asetukset → Asetustila is always reachable. The price chart has 23/24/25 hour columns on DST-change days (real local hours).
- Prices: keep the store across fetches (drop slots older than 24 h before now). `latest-prices.json` starts at 00:00 CET (= 01:00 Finnish time), so after every successful merge the app task backfills the missing 15-minute slots of the current local day (at most 8 requests, stop at the first failure, only with a valid clock) with `GET v2/price.json?date=<slot start, ISO UTC>` (`pr_parse_single_json` + `pr_set_slot`); this also covers the first hour after a reboot.
- Boot: board → settings → if `set_net_complete` is false → **setup mode**, else STA. **Owner decision (2026-11-28): setup mode is never entered automatically**; without Wi-Fi the station keeps reconnecting (backoff up to 30 s). Setup mode only on first boot or from Asetukset → "Asetustila (oma Wi-Fi)"; leave it by saving on the page or "Peruuta" (restart).
- **Night mode** (Asetukset → "Näyttö"): `set_disp_t {night, off_min, on_min}` in `set_all_t.disp`, stored as blob `disp` (defaults: off, 22:00 → 07:00; 15-minute steps; `off == on` means never). `app_set_display()` validates, updates the state and posts `APP_CMD_SAVE_DISP` (the app task saves and logs one line). The UI's 1 s snapshot timer (`ui_frame.c`) computes `in_night = time_valid && night && set_disp_is_night(local minute of day)` and calls `ui_screen_set_night_window()`. In `ui_core.c` (UI task, same task that polls the touch): in the window and 60 s without touch → `brd_backlight_set(0)`; while dark the first touch only wakes the screen (backlight 100) and is swallowed until release (LVGL sees no press); leaving the window wakes a dark screen; before SNTP is valid the screen stays on. Plug control, price fetch and polling are not affected.
- Big buffers (HTTP responses 32 KB, price JSON, snapshots) in PSRAM (`heap_caps_malloc(..., MALLOC_CAP_SPIRAM)` or `EXT_RAM_BSS_ATTR`).

## 5. Interface contracts

Public headers already written by T00 (implement them exactly; extra functions are fine):
`components/common/include/ps_types.h`, `ps_port.h`, `components/prices/include/pr.h`, `components/control/include/ctl.h`, `components/shelly/include/sh.h`, `components/settings/include/set.h`, `components/net/include/net.h`.

Written by the owning task, to this contract:

### board (T2) — `brd.h`
Copy nav-display `components/board` and keep: `brd_init`, I2C, IO expander, `brd_backlight_set/get`, LCD (`brd_lcd_init`, `brd_lcd_panel`, `brd_lcd_draw`, `brd_lcd_fill`), touch (`brd_touch_init`, `brd_touch_get`), self-test (colours, gradients, backlight, touch; no SD/CAN/buzzer). Remove SD, CAN, buzzer. **Pin-map risk:** nav uses R0/R1 = GPIO1/2 and VSYNC = GPIO3; the old pörssisähkö Arduino project used R3..R7 = 2,3,42,41,40 and VSYNC = 6. Keep nav's map as default and add a Kconfig choice `BRD_PINMAP` (NAV / PORSSISAHKO) next to the existing `BRD_LCD_TIMING`, so the owner can switch after the HW self-test. Document both in the README.

### shelly platform client (T5) — `sh_cloud.h` (target only, in `components/shelly`)
```c
esp_err_t sh_cloud_get(const char *host, const char *key, const char *const *ids, const uint8_t *ch, int n,
                       sh_status_t *out, int *http_status, char *err, size_t errlen);  /* chunks of 10 ids */
esp_err_t sh_cloud_set(const char *host, const char *key, const char *id, uint8_t ch, bool on,
                       int *http_status, char *err, size_t errlen);
```
Uses `net_https`. Paces all calls ≥ 1100 ms apart (internal mutex). `err` gets the Shelly error text (e.g. "UNAUTHORIZED"), never the key.

### settings NVS backend (T6) — `set_nvs.h`
`esp_err_t set_nvs_init(void);` (nvs_flash_init, erase + re-init on version/no-free-pages) and `const set_backend_t *set_nvs_backend(void);` (namespace `panel`, blobs, keys ≤ 15 chars).

### app (T9) — `main/app.h` (used by UI T7 and setup T10)
```c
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
void app_set_display(const set_disp_t *d);   /* night mode: validate, show at once, save blob "disp" */
void app_setup_page_open(void);   /* STA: new 6-digit PIN valid 10 min, start web server */
void app_setup_page_close(void);
void app_enter_setup_mode(void);  /* restart into SoftAP setup mode */
void app_restart(void);
```

### setup web (T10) — `main/app_setup.c/.h`, `main/web/setup.html` (embedded)
- `esp_err_t app_setup_start(bool ap_mode);` / `void app_setup_stop(void);` (esp_http_server; pattern from nav `main/app_update.c`). `app_setup_stop` never blocks (PIN cleared at once, `httpd_stop` in a helper task); a request body that stalls gets 408 (2 receive timeouts / 15 s); JSON nested deeper than 16 gets 400, and the build sets `CJSON_NESTING_LIMIT=32`.
- AP mode: no PIN, `/api` only from 192.168.4.0/24 (others 403). STA mode: every API call needs header `X-Pin` = current PIN; 5 wrong PINs close the page; PIN expires after 10 min.
- `GET /` page (Finnish, as the mockup's phone), `GET /api/state` (ssid, host, key_mask, plugs; never secrets), `GET /api/scan`, `POST /api/test` (body: host, key (empty = stored, only when the host equals the stored host), plugs → per plug found/online/model via `sh_cloud_get`), `POST /api/save` (empty password = keep stored for the same SSID; empty key = keep stored only for the same host; validate everything first with `sh_normalize_host`, `sh_id_valid`, `set_plug_valid`; then save plugs before net under `set_nvs_lock`; restart after the response). Captive portal: unknown paths redirect to `/` in AP mode.

### ui (T7) — `main/ui/`
LVGL port from nav (`ui_core.c`: display flush with the board's framebuffers, GT911 input, LVGL task), fonts generated with ä/ö/å/–/≤/≥/·/° (sizes as the mockup: 14–30 px UI, 96 px price digits), theme colours from the mockup. Pages: Hinnat, Pistorasiat, Asetukset (+ Asetussivu overlay), setup-mode screen, splash ("Yhdistetään…", "Haetaan aikaa…"). Reads `app_get_snapshot` at most every 1 s, change-detects, never holds a lock while drawing. Tap on a chart bar: popup 3 s. Long-press on ± repeats.

## 6. Hardware facts (from both projects)

Console UART0 115200 on the CH343 port. 16 MB flash, 8 MB octal PSRAM. Two framebuffers in PSRAM + 10-row bounce buffer. nav runs PCLK 24 MHz with PSRAM at 120 MHz. Partition table copied from nav (two OTA slots, nvs at 0x9000 24 KB): OTA is not used yet but the table is ready for it.
