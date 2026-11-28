# prices (T3)

Pure C store for Finnish 15-minute spot prices (c/kWh incl. VAT). No ESP-IDF headers; JSON via cJSON
(`REQUIRES json` on target). Public API: `include/pr.h`. All times are UTC seconds (`ps_utc_t`); local
time / DST never enters here.

## API

- `pr_init(st)` – empty store. `pr_store_t` is about 2.3 KB (`PR_MAX_SLOTS` = 288 slots), no heap.
- `pr_merge_json(st, json, len, drop_before, &n)` – parse `{"prices":[{"price","startDate","endDate"}...]}`
  and merge. Returns `PS_OK`, `PS_ERR_PARSE` (not JSON, not an object, no `"prices"` array; store unchanged)
  or `PS_ERR_ARG`. `n` = slots read (after expansion).
- `pr_parse_single_json(json, len, &price)` - the `v2/price.json?date=<ISO UTC>` reply `{"price": number}`; anything else
  is `PS_ERR_PARSE` (`price` untouched).
- `pr_set_slot(st, start, price)` - set one slot (`start` must be a multiple of 900 s, else `PS_ERR_ARG`): replace if
  present, else insert in order. Full store: oldest dropped; a slot older than everything is rejected (`PS_ERR_FULL`).
  The app uses both to backfill the first Finnish hour (00:00-01:00 local = 23:00-00:00 CET), which
  `latest-prices.json` does not return, after a reboot.
- `pr_index_at`, `pr_price_at` – slot containing `t` (`[start, start+900)`), else -1 / false.
- `pr_first_start`, `pr_last_end` – 0 when empty.
- `pr_hourly(st, start, hours, out)` – mean of the slots whose start lies in each hour; `NAN` if none
  (partial hours average what exists).
- `pr_parse_iso_utc` – `YYYY-MM-DDTHH:MM:SS[.fff][Z]` (also a space instead of `T`). Own days-from-civil, no
  `timegm`/`mktime`. Rejects invalid dates (leap years checked), offsets such as `+02:00`, trailing junk and
  years before 1970. The fraction is ignored.
- `pr_parse_http_date` – HTTP `Date` header, RFC 7231 IMF-fixdate only (`Sat, 28 Nov 2026 19:43:12 GMT`):
  English names, two-digit day, ` GMT`, weekday checked against the date, years from 1970. The app uses it to
  set the clock from the price API response while SNTP has not synced.

## Behaviour

- Merge works on a copy and commits at the end, so a failed parse never changes the store.
- A slot with an existing start is replaced; others are inserted in order (ascending, no duplicates). The API
  lists slots newest first; order in the JSON does not matter.
- After merging, slots with `start + 900 <= drop_before` are removed (`drop_before` 0 = keep all). The app
  passes now - 24 h, so the first hour of the Finnish day (22:00-23:00 UTC in winter), which the API no
  longer returns after 00:00 CET, survives from the earlier fetch while the RAM store lives (after a reboot
  the app backfills it with `pr_set_slot`).
- Overflow drops the oldest slots. A new slot older than everything in a full store is ignored.
- Entries with a missing/invalid `startDate` or a non-numeric `price` are skipped. Negative prices are fine.
- If `endDate` is present and the entry spans about 60 min (30/45 also work, at most 4 slots) it is expanded
  to that many 15-min slots with the same price, so an API switching to hourly slots still works. Without
  `endDate`, or with a 15 min span, one slot is stored.

## Limits

- Slots are always 15 min; slot starts are not required to be 15-min aligned but lookups assume
  `PS_SLOT_SEC` coverage. Spans over 60 min are cut to four slots.
- Prices are `float` (about 7 digits, ample for c/kWh).
- Not thread safe; the caller (app task / snapshot copy) serialises access.

## Tests

`test/host/test_single.c` (single-slot parse + set_slot), `test/host/test_iso.c`, `test_store.c`, `test_fixture.c` (real API response in `test/host/fixtures/`,
embedded as `latest_prices_json.h` so tests do not depend on the working directory). Run:
`powershell -ExecutionPolicy Bypass -File tools\test.ps1 -Filter prices`.
Regenerate the header from `latest-prices.json` with `fold -w 100` + quoting (see its first line); the
fixture tests assume the stored data (192 slots, 2026-11-24T23:00Z to 2026-11-26T22:45Z).
