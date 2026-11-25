# control (T4)

Price-threshold control of the Shelly plugs. Pure C (no ESP-IDF, FreeRTOS or LVGL), API in
[`include/ctl.h`](include/ctl.h), code in [`src/ctl.c`](src/ctl.c). It is a port of the Node
prototype `shelly_poc/control.js` (`decide`, `tick`, `buildPlan`) and behaves the same as the
simulation in [`docs/ui-mockup.html`](../../docs/ui-mockup.html) (`decide`, `plan`, `nextSwitch`).

`ctl.c` only reads `pr_store_t` fields (`s[]`, `n`); it calls no `pr_*` function.

## Rules

| Price `p` (c/kWh)              | Decision |
|--------------------------------|----------|
| `p <= on_below`                | ON       |
| `p >= off_above`               | OFF      |
| in between                     | KEEP     |
| NaN or ±inf                    | KEEP     |
| thresholds invalid (see below) | KEEP     |

- **Both edges are inclusive.** With `on_below == off_above` there is no KEEP band, and a price
  that equals the threshold is **ON**, because ON is checked first (as in the prototype).
- **Valid thresholds** (`ctl_thr_valid`): both finite, both in `CTL_THR_MIN..CTL_THR_MAX`
  (-50..200, inclusive), and `on_below <= off_above`. Equal values are allowed.
- **Edge-triggered** (`ctl_evaluate`, one call per plug per controller tick):
  a command is returned only when the mode is AUTO, a price is known, the plug state is known,
  the decision is ON/OFF, and the decision differs from `last_applied`, the last decision the
  controller acted on.
  - If the plug already is in the wanted state, no command is returned, `last_applied` is set
    and `override` is cleared.
  - Otherwise the caller switches the plug and calls `ctl_command_done(s, on)` **only on
    success**. If the command fails, `last_applied` stays as it was, so the next tick sends the
    same command again.
- **Manual override**: a manual switch in AUTO (`ctl_manual_switch`) only sets `override` (for
  the UI text "Käsiohjaus voimassa seuraavaan rajaan"). It holds because the controller only
  acts on a *change* of decision: it lasts until the price crosses to the *other* threshold.
- **MANUAL mode**: `ctl_evaluate` never returns a command and never changes the state.
- **Settings change** (mode or thresholds, also MANUAL -> AUTO): `ctl_settings_changed` resets
  `last_applied` to -1 and clears `override`, so the next tick applies the current price at once.
  If the price is in the KEEP band at that moment, nothing happens until a threshold is reached.

## Plan, next switch, summary

- `ctl_plan` fills one entry per store slot: `-1` for slots that ended at or before `now`
  (`start + 900 <= now`) and for every slot in MANUAL mode, otherwise the planned plug state
  (0/1). It simulates exactly what `ctl_evaluate` will do with a plug that obeys every command,
  starting from `plug_on` and `s->last_applied` (`s == NULL` = nothing applied). The slot that
  contains `now` uses the same logic, so a switch that the next tick will make already shows in
  the current slot. Slots with a NaN price keep the state; gaps in the store are ignored (the
  controller has no price there and does nothing).
- `ctl_next_switch` finds the slot that contains `now`, takes its planned state as "current"
  and returns the first later slot whose planned state differs (`at` = its start, `on`, `price`).
  Not found when: no slot contains `now` (no price now, before/after the data or in a gap),
  MANUAL, or no change for the known prices.
- `ctl_summarize` sums the planned ON time inside `[now, now + window_sec)`: the current slot
  counts from `now` (`end - max(start, now)`, as the prototype), and the slot at the window end
  is clipped to the window end. `avg_on_price` is the plain mean of the prices of the ON slots
  that overlap the window (finite prices only; NaN when none). `truncated` is true when the
  prices end before the window does (also for an empty store).

## Examples

Thresholds 10 / 20 (ON at or below 10 c, OFF at or above 20 c):

| Prices in order      | Plug (starts OFF, nothing applied) | Commands      |
|----------------------|------------------------------------|---------------|
| 15, 12, 10, 11, 19.99| OFF, OFF, ON, ON, ON               | ON at 10      |
| 20, 25, 15, 10.01    | OFF, OFF, OFF, OFF                 | OFF at 20     |
| 10, 9, 20            | ON, ON, OFF                        | ON, OFF       |

Override: ON is applied at 8 c, then the user switches OFF. Prices 8, 5, 15, 10, -2 keep it OFF
(no crossing). At 20 c the OFF decision is adopted without a command (plug already OFF). At 9 c
the plug is switched ON again.

Approved mockup data (`docs/ui-mockup.html`, 25.-26.11.2026, verified in
`test/host/test_ctl_plan.c`): with 10 / 20 the plug is OFF all day (first decisive price 24.02 c
at 07:00 is OFF), switches ON at 25.11 20:45 (9.02 c) and the next switch is OFF at
**26.11 01:30** (22.64 c). From 20:45 the next 24 h have 4.75 h ON at a mean of 10.80 c. With
only today's prices the plug stays ON to midnight (3.25 h, "truncated").

## Edge cases and decisions

- Invalid thresholds never switch (decision KEEP), even though the prototype would still compare
  them. The settings model only stores valid thresholds, so this only guards against bad input.
- Infinite prices are treated like NaN (KEEP).
- A failed command at a crossing is retried on the next ticks while the price stays decisive. If
  the price moves into the KEEP band before a retry succeeds, the controller waits for the next
  decisive price (same as the prototype). `ctl_plan` assumes every command succeeds.
- `ctl_plan` takes `plug_on` as a bool. When the plug state is unknown the caller decides what
  to show (the prototype started from "unknown" and only showed states after the first decision).
- A manual switch while nothing has been applied yet (`last_applied == -1`, e.g. right after boot
  or a settings change) is replaced by the current decision on the next tick if the price is
  decisive. This is the prototype's behaviour: at boot the controller takes control.
- A corrupt `st->n` (negative or above `PR_MAX_SLOTS`) is clamped; NULL arguments are safe.

## Tests

`components/control/test/host/`:

- `test_ctl_decide.c`: `ctl_thr_valid` and `ctl_decide` tables (edges, negative prices, equal
  thresholds, NaN/inf, invalid thresholds), sweep around both thresholds.
- `test_ctl_evaluate.c`: edge triggering, no repeated sends, adopting the plug state, override
  holding until the next crossing, settings change re-applying, MANUAL, unknown plug/price,
  failed command retry.
- `test_ctl_plan.c`: plan / next switch / summary on the real mockup prices and small cases
  (slot boundaries, NaN, gaps, window clipping, truncation).
- `test_ctl_property.c`: randomized (fixed seeds, 4 x 4000 trials): ticking `ctl_evaluate` with
  an ideal plug reproduces `ctl_plan` exactly, also after random manual switches with a re-plan;
  `ctl_next_switch` and `ctl_summarize` match a brute-force walk; with failing commands no
  command is ever sent in MANUAL, on NaN, in the KEEP band or to a plug already in that state.

Run (own build folder when agents work in parallel):

```powershell
powershell -ExecutionPolicy Bypass -File tools\test.ps1 -Filter control
```
