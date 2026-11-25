# Tasks

Orchestrator: T00 (Claude Opus 5.5). Each task is done by one agent; the model is chosen per task. Status is updated by T00 only.

| # | Task | Model | Needs | Wave | Status |
|---|---|---|---|---|---|
| T00 | Scaffold, shared headers, harness, ARCHITECTURE | Opus (orchestrator) | — | 0 | done |
| T2 | Bring-up: sdkconfig.defaults, board component (copied/trimmed, pin-map Kconfig), LVGL port + fonts (ä/ö) + test screen, image builds | Sonnet | T00 | 1 | todo |
| T3 | prices: `pr.h` implementation + host tests (fixtures from the real API) | Sonnet | T00 | 1 | done |
| T4 | control: `ctl.h` implementation + host tests (port the prototype behaviour) | Opus | T00 | 1 | todo |
| T5 | shelly: `sh.h` (pure) + host tests; `sh_cloud.c` client | Sonnet | T00 (client links after T8) | 1 | todo |
| T6 | settings: `set.h` model + RAM-backend host tests + NVS backend | Sonnet | T00 | 1 | todo |
| T8 | net: Wi-Fi STA (persistent) / SoftAP + captive DNS / scan / SNTP / `net_https` | Sonnet | T00 | 1 | todo |
| T7 | UI pages (LVGL) per mockup | Sonnet | T2, T4, T3 | 2 | todo |
| T10 | Setup web server + page | Sonnet | T5, T6, T8 | 2 | todo |
| T9 | Integration: app task, state, controller loop, boot flow | Opus | all above | 3 | todo |
| HW | Flash + hardware tests with the owner (COM ports) | T00 + owner | T9 | 3 | todo |
| T11 | README, BUILD.md, USER_GUIDE.md | Haiku | T9 | 4 | todo |
| T12 | Final review incl. security of setup page and secrets | Opus | all | 4 | todo |

## Hand-back format (every agent)

1. What was done (files).
2. Build/test commands run and their result (paste the summary lines).
3. Deviations from ARCHITECTURE.md and anything T00 must change (headers, sdkconfig, other tasks).
4. Open risks.

## Notes for later tasks (from hand-backs)

- **T9:** `pr_merge_json` copies the whole store on the stack (~4.6 KB: 288 slots × 16 B). The task that calls it needs ≥ 12 KB stack, or call it on a store kept in PSRAM with a PSRAM scratch copy. (T3)
