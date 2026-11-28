# net (T8, target only)

Wi-Fi station (kept connected), setup SoftAP with captive DNS, scan, SNTP and HTTPS. Contract: `include/net.h` (T14 added `net_time_sntp`, `net_time_set_fallback` and `net_http_result_t.date`, authorised by T00). Files: `src/net.c`, `src/net_dns.c`, `src/net_priv.h`.

## API summary

| Function | Notes |
|---|---|
| `net_init()` | Once. `esp_netif_init`, default event loop (`ESP_ERR_INVALID_STATE` tolerated), creates the STA and AP netifs, `esp_wifi_init` (Wi-Fi NVS off, storage RAM), registers handlers, sets log tags `wifi`, `esp_netif_handlers`, `wifi_init` to WARN (they print SSID / IP at INFO). Settings must init NVS separately (PHY calibration uses it if present). |
| `net_sta_start(ssid, pass)` | Station mode, connects, reconnects forever. May be called again with new credentials. |
| `net_state() / net_ip() / net_rssi() / net_offline_ms()` | Thread-safe (mutex). `net_rssi` queries the driver, 0 when not connected. |
| `net_ap_start(ssid, cap, pass, cap)` | Setup mode, see below. `ssid_cap >= 18`, `pass_cap >= 9`. |
| `net_sta_try(ssid, pass, timeout_ms)` / `net_sta_try_end()` | Setup mode only (state `NET_AP`, else `ESP_ERR_INVALID_STATE`). See "Connection test". |
| `net_scan(out, max, &count)` | Blocking (about 3 s). Hidden SSIDs skipped, duplicates merged keeping the strongest, sorted strongest first. Needs Wi-Fi started (after `net_sta_start` or `net_ap_start`). Fails with a Wi-Fi error if a connect attempt is running at the same moment. |
| `net_time_valid()` | True after the first SNTP sync callback or a `net_time_set_fallback()`. |
| `net_time_sntp()` | True after the first SNTP sync callback only. |
| `net_time_set_fallback(utc_s)` | While SNTP has not synced: `settimeofday` (only if off by >= 2 s) and `net_time_valid()` becomes true. `ESP_ERR_INVALID_STATE` after an SNTP sync, `ESP_ERR_INVALID_ARG` before 2024. The app feeds it the price API's `Date` header. |
| `net_https(...)` | See below. |

## States

`NET_OFF` (before any start) - `NET_CONNECTING` (after `net_sta_start`, and again after every disconnect or lost IP) - `NET_CONNECTED` (IP held) - `NET_AP` (setup mode; the station reconnect logic is off). `net_offline_ms()` counts from `net_sta_start` (never had an IP) or from the last disconnect until the IP returns; 0 when connected, in AP mode and before start. The app uses it for a log reminder after 120 s offline (setup mode is never entered by itself).

## Reconnect policy

On `STA_DISCONNECTED` (or lost IP) a one-shot esp_timer calls `esp_wifi_connect()` after 1 s, 2 s, 4 s, 8 s, 16 s, then every 30 s. A new IP resets the backoff to 1 s. No retry limit (the app decides about setup mode). `net_ap_start` stops reconnecting.

## SNTP

`esp_netif_sntp` is started once, at the first IP: `pool.ntp.org`, then `time.google.com` (the second server needs `CONFIG_LWIP_SNTP_MAX_SERVERS=2`; without it only the pool is used). The time zone is set by the app. It keeps syncing on lwIP's default interval (1 h). If NTP never answers (blocked UDP 123), the app sets the clock from the HTTPS `Date` header through `net_time_set_fallback`; the next SNTP sync overrides it.

## Setup mode (`net_ap_start`)

APSTA mode (the idle STA half is needed for scanning). SSID `Porssi-Setup-XXXX` (last 2 bytes of the SoftAP MAC, upper-case hex), WPA2/CCMP, 8-digit password from `esp_random()`, channel 6, max 2 clients, HT20, 192.168.4.1/24 with the IDF DHCP server. The DHCP server offers 192.168.4.1 as DNS. The password is returned in the caller's buffer and never logged. Calling it while the station is running stops the station (no reconnect) and switches to APSTA; the normal way out is a restart.

## Captive DNS (`net_dns.c`)

One task (`net_dns`, 3 KB stack, priority 3, one 512 B static buffer), UDP port 53. A standard query for type A / class IN gets one answer, 192.168.4.1, TTL 30 s. Every other packet (AAAA, others, responses, malformed) is ignored, as specified. Started by `net_ap_start`; it is never stopped (setup mode ends with a restart).

## Connection test (`net_sta_try`)

For the setup page's "Testaa yhteys". After `net_ap_start` (APSTA) it sets the STA config, calls `esp_wifi_connect()` once and waits for an IP (poll 100 ms). No auto-reconnect: the retry timer is off in AP mode. Results: `ESP_OK` got IP (station stays connected so `net_https` works over it, until `net_sta_try_end()` or the next try, which first disconnects); `ESP_ERR_NOT_FOUND` disconnect reason 201 (no AP with that name); `ESP_ERR_INVALID_RESPONSE` any other disconnect during the try (4-way handshake timeout 15/204, auth 2/202, assoc 203, 205: wrong password or security mismatch); `ESP_ERR_TIMEOUT` no disconnect and no IP before `timeout_ms` (associated but DHCP missing, or still searching). On failure the station is disconnected. SSID and password are never logged. Blocking: call from the http server task or a worker, not the Wi-Fi event task. The AP moves to the router's channel while connected (phones normally follow; a dropped phone must reconnect to the setup AP). The IP is not published through `net_ip()` (state stays `NET_AP`).

SNTP / time: not started during a try. IDF's default `CONFIG_MBEDTLS_HAVE_TIME_DATE=n` means certificate "valid from/to" are not checked, so TLS works with an unset clock (1970). If that option is ever enabled, a try would fail TLS verification until SNTP has synced; then start SNTP in the try and wait about 5 s.

## HTTPS (`net_https`)

`esp_http_client` + `esp_crt_bundle_attach`; methods GET POST PUT DELETE PATCH HEAD; `content_type` (optional) and `body` (NUL-terminated string, optional); only `https://` URLs. The body is collected through the event handler into `resp` up to `resp_cap - 1` bytes and always NUL-terminated; `res->truncated` is set if more arrived, `res->status` is the HTTP status (0 without a response), `res->len` the stored bytes, `res->date` the response `Date` header ("" if missing or longer than 39 bytes). Redirects are not followed (`disable_auto_redirect`): a 3xx comes back as the status, so a URL holding the Shelly key is never re-sent to another host. Return value is the `esp_err_t` of the transfer (HTTP error statuses are `ESP_OK` with `status != 200`). The timeout (default 10 s if <= 0) applies to connect and to each read. Logging: on failure one warning with `host/path` only (everything from `?` on is cut); the URL is never logged in full. Thread-safety: calls are serialised by an internal mutex, but the design is one caller (the app task); the response buffer belongs to the caller and must not be shared between concurrent calls. The key may be in the URL: never log `url` in the caller either.

## RAM notes

Wi-Fi: 8 static RX, 16 dynamic RX, 16 dynamic TX (PSRAM first), 16 cache TX buffers in internal RAM (do not set 0: WPA2 handshake fails with PSRAM TX buffers, learned in nav-display). TLS needs about 40-50 KB of internal RAM during the handshake unless `CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y` (then mostly PSRAM). Scan allocates 40 records (about 3 KB) in PSRAM, freed on return. The binary of the compile check is about 0xEA900 bytes with Wi-Fi + TLS + http client.

## sdkconfig needs (to merge into the project `sdkconfig.defaults`)

```
CONFIG_SPIRAM=y                      # (already, nav-like)
CONFIG_SPIRAM_USE_MALLOC=y
CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP=y
CONFIG_MBEDTLS_CERTIFICATE_BUNDLE=y  # IDF default y; required by esp_crt_bundle_attach
CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y  # recommended (TLS in PSRAM)
CONFIG_LWIP_SNTP_MAX_SERVERS=2       # second NTP server (default is 1)
CONFIG_LWIP_TCPIP_TASK_AFFINITY_CPU0=y   # as nav, optional
```

If the Shelly TLS server sends 16 KB records, keep nav's `CONFIG_MBEDTLS_ASYMMETRIC_CONTENT_LEN=y`, `..._IN_CONTENT_LEN=16384`, `..._OUT_CONTENT_LEN=4096`. Not needed: Wi-Fi NVS, `nvs_flash` (the component does not use it).

## Compile check

`test/target/t8` (never flashed): `powershell -ExecutionPolicy Bypass -File test\target\t8\build-t8.ps1` builds into `test/target/t8/build`.
