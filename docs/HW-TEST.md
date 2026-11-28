# First real run: hardware test checklist (T00 + owner)

Firmware: full app (T9). Flash through the CH343 UART port with `tools\build.ps1 -Flash -Port COMx` and keep the
serial monitor open the whole time. Log lines below are quoted as they appear (tag `app` / `main` / `setup`).
Secrets (Wi-Fi password, Shelly key, PIN, AP password) must **never** appear in the log: check this at every step.

Before starting: note the current spot price (porssisahko.net) and the state of one test plug in the Shelly app.
For a clean first run erase NVS (`idf.py -p COMx erase-flash` before flashing) so the panel starts in setup mode.

## 1. Boot and setup mode (phone)

- [ ] Log: `main: porssi_panel 0.1.0 ...`, `PSRAM 8388608 B ...`, `settings: network incomplete, 0 plug(s); mode SETUP`.
- [ ] Log: `main: setup mode: access point and setup page up`, `setup: setup server started (AP, no PIN)`.
- [ ] Screen: setup-mode screen with `Porssi-Setup-XXXX`, the 8-digit password and the QR code. No "Peruuta" button (no network stored yet).
- [ ] Phone: scan the QR (or join manually). The captive portal pops up (or open `http://192.168.4.1/`).
- [ ] Page: Wi-Fi scan lists networks; enter Wi-Fi, Shelly server, auth key, one or two plugs (name + device id).
- [ ] "Testaa yhteys": Wi-Fi OK, each plug found/online with its model. (The phone may drop off the AP for a moment.)
- [ ] "Tallenna": page confirms, panel restarts after about 1.5 s.

## 2. STA boot, time and prices

- [ ] Log: `settings: network complete, N plug(s); mode STA`. Screen: splash "Yhdistetään Wi-Fiin…" -> "Haetaan aikaa…" -> "Haetaan hintoja…".
- [ ] Log: `app: Wi-Fi connected, IP 192.168.x.y, RSSI -nn dBm`, `app: time set by SNTP: dd.mm. hh:mm (local)` (Finnish time, check DST).
- [ ] Log: `app: heap (after first TLS request): ...` and `app: prices: NNNNN B, 192 slots parsed, store 192 slots up to dd.mm. hh:mm`
      (192 after about 14:00 when tomorrow is published, else about 96; the API day ends at 00:00 CET, so "up to" shows 01:00 local).
- [ ] Screen: Hinnat page, current price equals porssisahko.net for the current 15 min slot; the bar of "now" is right.
- [ ] Note the price fetch time; one hour later the log shows the next `prices:` line.

## 3. Plug status

- [ ] Log within 10 s of the IP: `app: plug 1: ON` (or `OFF`). Pistorasiat page: state, power (W), model and name match the Shelly app.
- [ ] Switch the plug in the Shelly app: the panel follows within about 10 s (log `plug 1: OFF`).
- [ ] Asetukset: Wi-Fi with RSSI, IP, "Shelly: yhdistetty", plug count.

## 4. Manual switch

- [ ] Set the plug to KÄSI on the Pistorasiat page (log `plug 1: mode KÄSI, ON <= ..., OFF >= ...`).
- [ ] Tap the switch button: button greys out while the command runs, log `plug 1: manual OFF (KÄSI)` + `-> done`, the plug switches
      within about 2 s, the card follows. Repeat for ON.
- [ ] In AUTO: tap the switch: log `manual ... (AUTO override)` + `-> done; override until the next crossing ...`; the card shows
      "Käsiohjaus voimassa seuraavaan rajaan". Wait at least 30 s (two controller ticks): the plug must **not** switch back.

## 5. AUTO switching (thresholds around the current price)

Current price P (c/kWh). Asetukset -> plug -> AUTO:
- [ ] Set ON <= P + 5 and OFF >= P + 10, "Tallenna": within a few seconds log `plug 1: AUTO switch ON (price P c <= ...)` + `-> done`
      (or `AUTO ON already` if it was on). Plug is ON.
- [ ] Set ON <= P - 10 and OFF >= P - 5: log `AUTO switch OFF (price P c >= ...)`, plug OFF.
- [ ] Set ON <= P - 5 and OFF >= P + 5 (price inside the band): nothing is switched (KEEP).
- [ ] Pressing "Tallenna" without changing anything must not cancel a manual override.
- [ ] Reset the thresholds to the owner's values afterwards.

## 6. Plug offline / Shelly errors

- [ ] Unplug the Shelly plug (or switch its Wi-Fi off): within about 10-30 s the card shows "Shelly: ei yhteyttä" (log `plug 1: offline`).
      A manual switch now fails with a red text on the card ("Kytkentä: ..."), log `-> failed: ...`.
- [ ] Plug it back: status returns (log `plug 1: ON/OFF`); in AUTO a pending crossing is applied on the next tick.
- [ ] Optional (wrong key): not tested on the device unless the owner wants to; expected log `Shelly poll failed: UNAUTHORIZED ...`
      once, then at most every 5 min, cards show "Shelly: väärä avain (UNAUTHORIZED)".

## 7. Wi-Fi loss (owner decision 2026-11-28: setup mode is never entered automatically)

- [ ] Switch the router / access point off. Log `app: Wi-Fi lost, reconnecting`; prices and plugs stay on the screen, plug cards show the Shelly error.
- [ ] After 120 s without IP: log `app: no IP for 120 s, still retrying Wi-Fi (setup mode only from Asetukset)` (repeated every 10 min). The panel stays in normal mode.
- [ ] Switch the router on again: the panel reconnects by itself (backoff up to 30 s), prices and plug status update, AUTO control resumes.
- [ ] Setup mode is only reachable from Asetukset → "Asetustila (oma Wi-Fi)" (or on first boot).

## 8. Setup page in STA mode (PIN)

- [ ] Asetukset -> "Asetussivu": overlay with URL `http://<ip>`, a 6-digit PIN "Voimassa 10 min" and a QR code. Log `setup page opened (new PIN, valid 10 min)` (no PIN in the log).
- [ ] Open the URL on a phone in the same network: the PIN is asked; a wrong PIN 5 times locks the page.
- [ ] Close the overlay: log `setup page closed`; the page answers 403 afterwards. Re-open gives a new PIN.
- [ ] After 10 min without closing: log `setup page closed (PIN expired)`.

## 9. Reboot keeps the settings

- [ ] Change tab, thresholds and mode, wait 30 s, power-cycle: the panel comes back on the same tab with the same thresholds/modes and plugs.
- [ ] Asetukset -> "Asetustila (oma Wi-Fi)" -> confirm: restarts into setup mode; "Peruuta" brings it back.

## 10. Yötila (night mode)

- [ ] Asetukset network card shows the row "Yötila" ("pois" by default) and the buttons "Näyttö", "Asetussivu", "Asetustila (oma Wi-Fi)".
- [ ] "Näyttö": set Yötila PÄÄLLÄ, "Näyttö sammuu" to 2 minutes from now (15-minute steps: pick the next quarter and wait for it), "Näyttö syttyy" a few hours later, "Tallenna": toast "Tallennettu", log `app: display: night mode on HH:MM-HH:MM`, the card row shows the window. With POIS the two steppers are greyed and do nothing.
- [ ] Do not touch the panel. At the start time plus 60 s idle the backlight goes fully off (log `ui: night mode: screen off`). Plug control, price fetch and Shelly polling keep running (log lines continue).
- [ ] Tap anywhere: the screen wakes at normal brightness and the tap does NOT press a button below it (try tapping on a plug switch or a tab). The next tap works normally.
- [ ] Leave it untouched for 60 s: dark again. Touching during the 60 s restarts the timer.
- [ ] Set the window so that it has ended (or Yötila POIS): the screen is on at once, also if it was dark, and never goes dark again.
- [ ] Reboot (power-cycle): the window is still stored; with the clock not yet valid the screen stays on until SNTP is up.
- [ ] Window across midnight (22:00-07:00): at 23:59 and 00:01 dark after 60 s idle, at 07:00 on again.

## 11. Review fixes (T14) and price backfill (T15)

Verified on 2026-11-28 (HW-4, HW-5) where marked [x].

- [x] Shelly key protection: on the setup page change the server and leave the key empty → "Testaa yhteys" says "Valtuutusavain puuttuu", "Tallenna" marks the key field ("Palvelin vaihtui: anna valtuutusavain uudelleen"). Same server + empty key still works.
- [x] Setup page close + immediate reopen (Asetukset → Asetussivu): reopens without delay, log `setup: setup server stopped`; the panel never freezes.
- [ ] 5 wrong PINs: the overlay closes with "Asetussivu suljettu", log `setup page locked after 5 wrong PINs: closed`.
- [x] Wi-Fi loss: plug cards show EI YHTEYTTÄ with "Ei Wi-Fi-yhteyttä"; after the router returns the real state comes back by itself.
- [x] Clock fallback: boot log shows `time set from HTTP Date header` (before SNTP) and then `time set by SNTP`.
- [ ] AUTO paused: before the clock is set or with no price for now, an AUTO card shows the yellow "AUTO keskeytetty: ei kelloa / ei hintaa" and the plug does not switch.
- [x] Quiet logs: no `POST … -> 200` line every 10 s; Shelly WARN lines only on errors.
- [x] Price backfill: after boot the log shows `prices: backfilled 4 slot(s) before <dd.mm.> 01:00` and Hinnat has data for 00:00–01:00 today (5 slots on some DST days; later hourly fetches log nothing).
- [ ] Splash with 0 plugs and no prices: the main view appears after 90 s.
- [ ] DST chart: check on 29 Mar 2027 (23 h day) or 31 Oct 2027 (25 h day), or with the t7 UI demo and a fake clock.

## 12. Numbers to note (hand to T00)

| When | Log line | Value |
|---|---|---|
| Boot | `main: PSRAM ... internal free` | |
| Boot end | `app: heap (boot): internal free ... (min ..., largest ...)` | |
| UI start + 4 s | `ui: MEM: ...` | |
| After first TLS | `app: heap (after first TLS request)` | |
| Every 10 min | `app: heap (periodic)`: internal min ever, app stack free | |
| Setup mode | `app: heap (boot)` in setup mode (AP + httpd) | |

Watch for: internal free below about 30 KB or `app stack free` below about 2 KB, any `Guru Meditation`, task watchdog,
picture shift/flicker while TLS runs, touch dropouts (T2 touch recovery), the plug card flicking back to the old state
for up to 10 s after a switch (cloud status lag; harmless, the controller is not affected).
