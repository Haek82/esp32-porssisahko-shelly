# Setup web (T10)

`main/app_setup.c/.h` (esp_http_server, port 80) and `main/web/setup.html` (one self-contained page, Finnish, inline CSS/JS, no external resources; embedded with `EMBED_TXTFILES "web/setup.html"`).

API: `app_setup_start(bool ap_mode)`, `app_setup_stop()`, `app_setup_set_pin(const char *pin, int64_t valid_until_ms)` (`valid_until_ms` on the `esp_timer_get_time()/1000` clock; `NULL`/`""` closes the page).

## Modes and security

- **AP mode** (`ap_mode = true`): no PIN. Unknown paths (`/generate_204`, `/hotspot-detect.html`, `/connecttest.txt`, ...) answer `302` to `http://192.168.4.1/` (captive portal). The AP itself is WPA2 (password shown on the panel). `/api/*` calls are accepted only from clients in the AP subnet 192.168.4.0/24 (peer address via `getpeername`, IPv4 or IPv4-mapped IPv6); others get `403 {"ok":false,"error":"network"}` (during the Wi-Fi test the station is also on the home network, where port 80 is reachable).
- **STA mode**: every `/api/*` call needs header `X-Pin: <pin>` (constant-time compare). Missing/wrong/expired/closed -> `403 {"ok":false,"error":"pin","reason":"missing|wrong|locked|expired|closed","left":N}`. 5 wrong PINs lock the page (403 `locked`) until `app_setup_set_pin` is called again. `GET /` (the page, no data) is served without a PIN; unknown paths give 404.
- Secrets never leave the panel: `/api/state` returns `key_mask` (`set_mask_secret`, e.g. `••••3f9c`) and `pass_set` (bool). Wi-Fi password, auth key and PIN are never logged. Request bodies are wiped after parsing.
- POST needs `Content-Type: application/json` (blocks cross-site form posts) and a body of at most 8 KB (`413` otherwise). A stalled body gets `408` and the connection is closed: at most 2 receive timeouts (10 s each) in a row and 15 s for the whole body (checked after each receive, so a handler ends within about 25 s), so one slow client cannot hold the server task. JSON nested deeper than 16 brackets/braces is rejected with `400 json` before parsing (`ps_json_nesting_ok`); the whole build also sets `CJSON_NESTING_LIMIT=32`.
- `app_setup_stop()` never blocks the caller: it clears the PIN at once and runs `httpd_stop()` in a short-lived helper task. `app_setup_start()` right after waits up to 2 s for that stop, then returns `ESP_ERR_INVALID_STATE`.
- All responses `Cache-Control: no-store`; the page has a CSP (`connect-src 'self'`, inline script only).
- One save per boot: after a successful save further saves return `409`.

## Endpoints

| Method, path | Request | Response |
|---|---|---|
| `GET /` | | the page (`text/html`) |
| `GET /api/state` | | `{"ok":true,"ap":bool,"ssid":"","pass_set":bool,"host":"","key_mask":"","max_plugs":4,"plugs":[{"name","id"}]}` |
| `GET /api/scan` | | `{"ok":true,"nets":[{"ssid","rssi","open"}]}` (strongest first, max 20; one retry if `net_scan` fails; `503 {"error":"scan"}` if still failing) |
| `POST /api/test` | `{"host","key","plugs":[{"name","id"}]}` plus, in AP mode, `"ssid","pass"` (empty host = stored host; empty key = stored key only when the normalized host equals the stored host (case-insensitive), else "Valtuutusavain puuttuu"; empty pass + same ssid = stored, same rule as save) | Starts a background job: `{"ok":true,"running":true}` (`409 busy` if one runs). Invalid input answers at once `{"ok":false,"running":false,"error":"<Finnish>"}`. |
| `GET /api/test/result` | | `{"ok":true,"running":true}` while running, then `{"ok":bool,"running":false,"error":"","http":200,"wifi":{"tested":bool,"ok":bool,"msg":"Verkkoa ei löydy"\|"Väärä salasana"\|"Ei IP-osoitetta ..."\|"Wi-Fi-yhteys toimii"},"plugs":[{"found","online","model","err"}]}`. `error` never holds the key. |
| `POST /api/save` | `{"ssid","pass","host","key","plugs":[{"name","id"}]}` | `200 {"ok":true}`, restart after about 1.5 s. `400 {"ok":false,"error":"validation","errors":{"ssid"\|"pass"\|"host"\|"key"\|"plugs"\|"p<i>name"\|"p<i>id": "<Finnish message>"}}`; `500 {"error":"save"}` |

## Validation (server side)

ssid 1..32 bytes; password empty or 8..63 bytes; host via `sh_normalize_host`; key: printable ASCII without `& # % + ? " \` and < 256 bytes; at most 4 plugs; name 1..31 bytes, valid UTF-8, no control characters; id via `sh_id_valid`, unique (case-insensitive).

Empty key = keep the stored one (error if none stored), but only when the normalized host equals the stored host (case-insensitive): the stored key is never sent to another server; otherwise field error `key`. Empty password = keep the stored one when the ssid is unchanged; for a different ssid it means an open network (the old password does not apply). Plugs are matched to stored ones by device id: channel, mode and thresholds are kept; new plugs get `set_plug_defaults`. Plugs not in the request are removed. Everything is validated before anything is written; then the plugs blob is saved first and the net blob last, all under `set_nvs_lock()` (from the load to the last write) so the app task's `set_save_plug_control` cannot interleave.

## Test flow (AP mode)

`/api/test` runs as a job because in AP mode the station first joins the entered Wi-Fi (`net_sta_try`, 15 s), then calls `sh_cloud_get`, then `net_sta_try_end`. The AP may change channel to the router's, so the phone can lose the connection for a moment. The page polls `/api/test/result` every 2 s (up to about 70 s) and ignores network errors while polling. In STA mode the same job runs without the Wi-Fi step (`wifi.tested=false`).
