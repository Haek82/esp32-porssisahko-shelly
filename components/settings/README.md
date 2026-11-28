# settings

Persistent settings of the panel (task T6): network (Wi-Fi + Shelly server/key), up to `PS_MAX_PLUGS` plugs (name, id, channel, mode, thresholds) and the last UI tab.

Split as in the nav-display project: a pure model plus a backend of function pointers.

- `set.h` / `src/set.c` (pure C, host-tested): defaults, validation, load/save, masking.
- `set_ram.h` / `src/set_ram.c` (pure C): RAM backend for host tests. Fixed table (8 keys x 1024 bytes), test hooks `fail_put`, `fail_get`, counter `puts`.
- `set_nvs.h` / `src/set_nvs.c` (target only): NVS namespace `panel`. `set_nvs_init()` runs `nvs_flash_init` (erase + re-init on `NO_FREE_PAGES` / `NEW_VERSION_FOUND`) and opens the namespace; `set_nvs_backend()` returns the backend. Every put is followed by `nvs_commit`. Values are never logged. `set_nvs_lock()` / `set_nvs_unlock()` (recursive mutex, created by `set_nvs_init`) serialise read-modify-write sequences across tasks: the setup page holds it from `set_load` to its last save, the app task around `set_save_plug_control`; every backend get/put takes it too.

## Storage format

One blob per area, keys `net`, `plugs`, `ui`, `disp`. Each blob is `{u32 magic "PSET", u16 version, u16 size}` + payload (raw struct). The header makes a future layout change fall back to defaults instead of reading garbage. Bump `SET_VERSION` in `set.c` when a struct changes (this resets the stored settings; add a migration if that matters).

`set_load` never fails on content: a missing key, wrong magic/version/size, unterminated strings, `plug_count > PS_MAX_PLUGS`, invalid plug (id, empty name, non-finite or unordered thresholds, bad mode) gives the defaults for that part only (net, plugs, ui, disp are independent). It returns `PS_ERR_IO` only if the backend itself failed (the result still holds defaults for the affected part).

Validation is self-contained in `set.c` (same rules as `ctl_thr_valid` and `sh_id_valid`), so the component has no link dependency on control or shelly sources, only on their headers.

## Night mode (blob `disp`)

`set_disp_t {bool night; uint16_t off_min, on_min}` (minutes of the day, multiples of 15, 0..1425) is `set_all_t.disp`, stored under key `disp` with the same header as the other blobs. It was added after the first release: `set_load` reads every blob by its own size (never `sizeof(set_all_t)`), so existing `net`/`plugs`/`ui` blobs stay valid and a missing `disp` gives the defaults (off, 22:00, 07:00). A `disp` blob with bad header/size, a non-boolean `night` byte or values that fail `set_disp_valid` gives the defaults for `disp` only. `set_save_disp` rejects (`PS_ERR_ARG`) invalid values. `set_disp_is_night(d, minute_of_day)` is true when `night` is set and the minute is inside [off, on) (wraps past midnight; off == on = never).

## API notes

- `set_save_plugs` rejects (`PS_ERR_ARG`) a count above `PS_MAX_PLUGS` or any invalid plug within the count. Validate and report on the setup page first (`set_plug_valid`).
- `set_save_plug_control(i, mode, thr)` rewrites only mode and thresholds of stored plug `i`; `PS_ERR_ARG` if the thresholds or mode are invalid, `i` is out of range or no valid plugs are stored.
- `set_save_net` forces NUL termination of all strings before storing.
- `set_factory_reset` calls the backend `erase_all`.
- `set_mask_secret("abcdef...3f9c")` gives `••••3f9c` (U+2022 as UTF-8, 12 bytes, plus the last 4 bytes of the secret, never starting inside a UTF-8 sequence). Empty or NULL gives `""`; shorter than 6 bytes gives only `••••`. The output is cut at a character boundary if the buffer is small. The longest result is 17 bytes including NUL, so a buffer of 16 is too small (the last char is dropped).

## Secrets

`net.pass` and `net.sh_key` are stored in plain NVS (no flash encryption configured) and are only returned by `set_load` to the firmware itself. Anything shown on the setup page or panel must go through `set_mask_secret`. Nothing in this component logs or prints a value.

## Tests

`test/host/test_set_disp.c`: night mode (defaults, round trip, corrupt blob, old blobs unaffected, `set_disp_is_night` incl. wrap-around). `test/host/test_set_model.c`: defaults, round trip, partial keys, corrupted blobs per part, `set_save_plug_control`, factory reset, backend errors, masking incl. UTF-8 bytes. Run: `powershell -ExecutionPolicy Bypass -File tools\test.ps1 -Filter settings`.

Compile check of the NVS backend: `test/target/t6/` (throwaway IDF project, `build.ps1` there).
