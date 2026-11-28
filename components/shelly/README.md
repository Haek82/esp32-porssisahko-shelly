# shelly

Shelly Cloud Control API v2 for the panel (task T5). Two layers:

- `sh.h` / `src/sh_parse.c` (pure C, host-tested, uses cJSON): parse `/v2/devices/api/get` responses, parse error bodies, build request bodies, validate the server host and device ids.
- `sh_cloud.h` / `src/sh_cloud.c` (target only): the HTTPS client on top of `net_https`.

## Parsing (`sh.h`)

- `sh_parse_get` fills `out[i]` for `ids[i]` / `channels[i]`. Missing numbers are `NAN`, an id absent from the response gives `found=false`. A device that exists but lacks the requested channel gives `found=true`, `on=false`, NAN values.
- The shape is detected from the status keys, not from `gen`: `switch:N` (Gen2+/Gen3: `output`, `apower`, `voltage`, `current`, `aenergy.total` Wh, `temperature.tC`) or Gen1 `relays[N].ison` + `meters[N].power/.total` (watt-minutes, divided by 60 to Wh) + `tmp.tC`.
- `online` accepts number, bool or string (`1`, `true`, `yes`, `on`). `gen` is not needed (the real Plug S Gen3 returns the string `"G2"`).
- Model = `code` (falls back to `type`). Name = `settings.sys.device.name` or `settings.name`; `null` gives an empty string. Strings are truncated on a UTF-8 boundary.
- `sh_parse_error`: `{"error":"X","data":{"messages":["m"]}}` becomes `X: m` (or `X`).
- `sh_build_*` JSON-escape ids and return -1 when the buffer is too small.
- `sh_normalize_host`: trims, strips `http(s)://` and anything from the first `/`, `?` or `#`, lowercases, allows only `[a-z0-9.-]`, requires a dot (no leading/trailing/double dots), at most 95 chars. A port is rejected.
- `sh_id_valid`: 6..23 chars of `[0-9a-zA-Z_-]`.

## Client (`sh_cloud.h`)

```c
esp_err_t sh_cloud_get(host, key, ids, ch, n, out, &http, err, errlen);  // chunks of 10 distinct ids
esp_err_t sh_cloud_set(host, key, id, ch, on, &http, err, errlen);
```

- URL: `https://<host>/v2/devices/api/get?auth_key=<percent-encoded key>` (and `/v2/devices/api/set/switch`), POST `application/json`, timeout 15 s.
- All calls are serialised by a mutex and start at least 1100 ms after the end of the previous call (the cloud allows 1 request/s). A caller can block for a few seconds.
- One 32 KB response buffer, allocated once from PSRAM (internal RAM as fallback).
- Logging: only `POST <host><path> -> <status>`, at WARN for a transport error or a status other than 200, else at DEBUG (one line per poll would flood the log). The URL and key are never logged; the URL copy is wiped after the request.
- Errors: `err` receives the Shelly text (`UNAUTHORIZED: ...`, `DEVICE_OFFLINE: ...`). HTTP 401 without an error body gives `UNAUTHORIZED`, other statuses `HTTP <code>`, transport failures `Network: <esp error>`. Return value is `ESP_OK` only for HTTP 200 (and a parsable list for get).
- On failure `out[]` entries of the failed chunk (and later) stay `found=false` / NAN.

## Tests

Host: `components/shelly/test/host/test_sh_parse.c` (Gen3 and Gen1 fixtures, offline, multi-channel, missing id, error bodies, garbage JSON, builders, host and id validation). Run with `tools\test.ps1 -Filter shelly`.

Target compile check: `test/target/t5/` (throwaway IDF project, `build.ps1` there). Not part of the firmware.
