# Tasks

Orchestrator: T00 (Claude Opus 5.5). Each task is done by one agent; the model is chosen per task. Status is updated by T00 only.

| # | Task | Model | Needs | Wave | Status |
|---|---|---|---|---|---|
| T00 | Scaffold, shared headers, harness, ARCHITECTURE | Opus (orchestrator) | — | 0 | done |
| T2 | Bring-up: sdkconfig.defaults, board component (copied/trimmed, pin-map Kconfig), LVGL port + fonts (ä/ö) + test screen, image builds | Sonnet | T00 | 1 | done |
| T3 | prices: `pr.h` implementation + host tests (fixtures from the real API) | Sonnet | T00 | 1 | done |
| T4 | control: `ctl.h` implementation + host tests (port the prototype behaviour) | Opus | T00 | 1 | done |
| T5 | shelly: `sh.h` (pure) + host tests; `sh_cloud.c` client | Sonnet | T00 (client links after T8) | 1 | done |
| T6 | settings: `set.h` model + RAM-backend host tests + NVS backend | Sonnet | T00 | 1 | done |
| T8 | net: Wi-Fi STA (persistent) / SoftAP + captive DNS / scan / SNTP / `net_https` | Sonnet | T00 | 1 | done |
| T7 | UI pages (LVGL) per mockup | Sonnet | T2, T4, T3 | 2 | done |
| T10 | Setup web server + page | Sonnet | T5, T6, T8 | 2 | done |
| T9 | Integration: app task, state, controller loop, boot flow | Opus | all above | 3 | done |
| HW | Flash + hardware tests with the owner (COM ports) | T00 + owner | T9 | 3 | done (2026-11-28) |
| T13 | Night mode (Yötila): scheduled backlight off, touch-to-wake, Näyttö dialog | Sonnet | HW-2 | 5 | done |
| T14 | Review fixes (T12 findings 1–15; owner: keep state when no price/clock, keep 8-digit AP password) | Opus | T12 | 6 | done |
| T15 | Price backfill: today's first local hour via v2/price.json (owner report) | Sonnet | HW-4 | 7 | done |
| T11 | README, BUILD.md, USER_GUIDE.md | Haiku | T9 | 4 | done |
| T12 | Final review incl. security of setup page and secrets | Opus | all | 4 | done |

## Hand-back format (every agent)

1. What was done (files).
2. Build/test commands run and their result (paste the summary lines).
3. Deviations from ARCHITECTURE.md and anything T00 must change (headers, sdkconfig, other tasks).
4. Open risks.

## Notes for later tasks (from hand-backs)

- **T9:** `pr_merge_json` copies the whole store on the stack (~4.6 KB: 288 slots × 16 B). The task that calls it needs ≥ 12 KB stack, or call it on a store kept in PSRAM with a PSRAM scratch copy. (T3)
- **T9:** `sh_cloud_get/set` block ≥ 1100 ms (pacing) + request time: call only from the app task. They return ESP_OK only for HTTP 200; `err` holds "UNAUTHORIZED", "HTTP n" or "Network: ...". A response > 32 KB is rejected; if many plugs ever hit that, request `select:["status"]` + `pick` for names. (T5)
- **T9:** real Gen3 response is 4.1 KB (status + settings), name may be null → show `set_plug_t.name`. Fixture: `components/shelly/test/host/fixtures/real_gen3_get.json` (redacted). (T00)
- **T9/T10:** `set_save_plugs` rejects invalid plugs (`PS_ERR_ARG`); validate before saving and show the reason. `set_save_plug_control` needs stored plugs. Settings blobs are raw structs: changing `set_net_t`/`set_plug_t` resets stored settings unless `SET_VERSION` gets a migration. (T6)
- **T9:** `net_https` is serialized and meant for the app task only; returns ESP_OK with status != 200 for HTTP errors; only https://. `net_ap_start` stops the station: leave setup mode by restart. Log `heap_caps_get_free_size(MALLOC_CAP_INTERNAL)` at boot and after the first TLS request (RAM risk with AP+STA+TLS). (T8)
- **T10:** `net_scan` fails while a connect attempt is running: retry once. Captive portal relies on DHCP offering 192.168.4.1 as DNS (untested on phones); AAAA queries are ignored (could slow the pop-up; one-line change in net_dns.c). (T8)
- **T12:** secrets are in plain NVS (no flash encryption). Check that no path sends `set_all_t` secrets to the web page or logs. (T6)
- **T9:** a manual switch while `last_applied == -1` (just after boot / while commands fail) is reverted on the next tick if the price is past a threshold. Prevent it: run `ctl_evaluate` as soon as the first plug status arrives (before the UI accepts switching), and when the user switches with `last_applied == -1`, set `last_applied` to the current `ctl_decide` result (if not KEEP) before `ctl_manual_switch`, so the override holds until the next crossing. (T4)
- **T9:** a failed command at a crossing is retried every tick while the decision stays the same; if the price moves into the band first, it is not retried (documented prototype behaviour). Show the failure on the plug card (`err`). (T4)
- **T7:** `ctl_plan` needs a known plug state; while the plug state is unknown (no status yet / offline) show the plan strip greyed out. Verified scenario (mockup data, 10/20 c, 25.11 20:45): ON now, next OFF 26.11 01:30 (22.64 c), 4.75 h ON in the next 24 h at 10.80 c. (T4)
- **T9 (from T10):** main/CMakeLists.txt: add `"app_setup.c"` to SRCS, `esp_http_server json settings shelly net esp_timer` (+ prices control common) to REQUIRES, `EMBED_TXTFILES "web/setup.html"`. Init order: `set_nvs_init()`, `net_init()` before `app_setup_start`. AP: `net_ap_start()` then `app_setup_start(true)`. STA: `app_setup_start(false)` + `app_setup_set_pin(pin, now_ms + 600000)`; call `app_setup_stop()` on PIN expiry / lock-out / close. The module restarts itself 1.5 s after a successful save. `/api/test` runs `sh_cloud_get` in the httpd task (net_https and sh_cloud are mutex-serialized, so it is safe; polling just waits).
- **T9 (from T2):** UI hook is `ui_start(build_cb)` (build runs once in the UI task with the lock held); `ui_lock()/ui_unlock()` recursive. Fonts `UI_FONT_14..30`, `UI_FONT_NUM` (96 px). Logs `MEM:` 4 s after UI start.
- **HW (from T2):** pin map default NAV; run the self-test (`CONFIG_PS_SELFTEST=y`) first and check picture, red gradient and the `redbits` step; if wrong switch `BRD_PINMAP` to PORSSISAHKO (and maybe `BRD_LCD_TIMING_PORSSISAHKO`, lower PCLK). Check touch corners. Shelly auth key of the owner is 92 alphanumeric chars (T10 key-charset rule is fine).
- **HW-1 (2026-11-25, owner + T00, COM11):** board self-test with `sdkconfig.selftest`: **pin map NAV and VENDOR timing are correct** (colours, gradients, red bits, backlight all good). Touch: GT911 at 0x5D, full range x 1..1001 / y 96..591. First run: every GT911 read failed with an I2C error for the whole touch step (bus stuck after init, no recovery); second run with an I2C scan before the step: 0 errors in two touch steps. → intermittent; the touch driver must recover by itself (bus reset + GT911 re-init after repeated errors). Assigned to T2 (follow-up).
- **T9 (from T7):** main/CMakeLists.txt: add `ui/ui_frame.c ui/ui_splash.c ui/ui_demo.c` (demo is empty without `UI_DEMO_DATA`), REQUIRES `prices control settings shelly net`; `ui_start(ui_app_build)` from `ui_frame.h`; set TZ + `tzset()` before the UI; `pin_until` on the `esp_timer_get_time()/1000` base; on poll failure clear `st.found`/`online` or set `err` (UI shows offline); `st_at == 0` and empty `err` = unknown (plan greyed). Splash stays until a price exists for now (or 90 s, always — fixed in T14). `CONFIG_LV_USE_QRCODE=y` added to sdkconfig.defaults by T00. UI demo: `test/target/t7/build.ps1 [-Plugs n] [-Scenario 0..3]`.
- **Open (from T9):** (1) setup mode entered automatically (Wi-Fi lost 120 s) never returns by itself → after a power cut where the router boots slowly the plugs stay uncontrolled until someone taps Peruuta. Proposed: auto-entered setup mode restarts into STA after 10 min if no phone is connected. Owner decision. (2) T10: add `app_setup_locked()` or self-stop on PIN lock-out. (3) T7: show `shelly_err` text (e.g. UNAUTHORIZED) on Asetukset, not only on plug cards. App task stack is 16 KB (TLS + NVS + pr store copy).
- **HW-2 (2026-11-28, owner + T00, COM11), real firmware 229fa6e:** setup mode on iPhone → page bug found and fixed (appendChild(null) crash hid the Wi-Fi list; fixed in 229fa6e) → test + save OK → STA: Wi-Fi 4 s (−40 dBm), prices 192 slots, SNTP OK, Shelly poll every 10 s all HTTP 200 with certificate validation. Manual switching ×4 OK (override kept). AUTO test with price 15.70 c: every threshold change gave the correct decision (switch ON, switch OFF, "already", keep in band), commands done in 1.6–1.8 s. Internal RAM free ~190 KB after TLS (min 175 KB), app stack free 10 KB. 0 warnings/errors in 60 min except the known flash HPM note. Setup page from Asetukset (STA + PIN) opens/closes. Owner decision: setup mode is never entered automatically (only first boot / Asetustila button).
- **Still to check on HW:** touch recovery under a real stuck bus (not reproduced since), reboot keeps settings, Wi-Fi loss + return, tomorrow's prices after 14:00, plan strip over midnight.
- **HW-3 (2026-11-28, owner + T00, COM11), firmware 3595018:** night mode verified by the owner: dark after 60 s idle inside the window, first touch wakes without pressing, settings saved. Found on the panel: double-encoded Finnish text from T13's edit (two variants: `Ã¤` and the C1-control form of the en dash) — fixed in 73125cf/3595018; `tools\test.ps1` now fails on both forms.
- **HW-4 (2026-11-28, owner + T00, COM11), firmware 349bb62 (all review fixes):** owner: all works. Log: Wi-Fi loss → plugs offline, auto-reconnect and polling resumed; setup page close/reopen clean (server stopped by helper task); connection test + save + restart OK; clock set from the HTTP Date header first, then SNTP 3 s later; no errors except the expected connect failures during the Wi-Fi outage and the benign empty core-dump notice at boot.
- **HW-5 (2026-11-28, owner + T00, COM11), firmware 2ce62da:** owner reported no data for 00:00–01:00 today (API list starts at 00:00 CET = 01:00 Finnish time; the store is RAM-only, so the previous day's slots were gone after restarts). Fixed by T15: after each fetch, missing slots from local midnight are fetched from v2/price.json. Boot log: `prices: backfilled 4 slot(s) before 28.11. 01:00`.
