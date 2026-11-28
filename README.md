# Pörssisähkö Shelly panel

A 7-inch touch panel that shows Finnish electricity spot prices and switches up to four Shelly plugs through Shelly Cloud. Each plug runs either automatically, by two price limits, or manually. The panel also has a scheduled night mode that switches the backlight off.

Built on ESP-IDF v5.5.4 and LVGL. Verified on hardware (see [docs/TASKS.md](docs/TASKS.md), results HW-1 to HW-3).

## Features

- **Prices:** Finnish 15-minute spot prices for today and tomorrow (tomorrow's prices arrive around 14:00), a current-price view, an hourly bar chart and a plan strip.
- **Plugs (AUTO):** the plug is ON when the price is at or below the ON limit and OFF when it is at or above the OFF limit. Between the limits it keeps its state. A manual switch holds until the next limit crossing.
- **Plugs (KÄSI):** manual only; the panel never switches the plug by itself.
- **Night mode (Yötila):** the backlight goes off in a daily window (15-minute steps, e.g. 22:00 to 07:00). A touch wakes the screen without pressing anything. Plug control continues at night.
- **Setup on the panel:** Wi-Fi, Shelly Cloud server, authorization key and plug device IDs are entered on a small setup web page served by the panel. Nothing is compiled into the firmware.

## Hardware

- Waveshare ESP32-S3-Touch-LCD-7B: ESP32-S3, 16 MB flash, 8 MB octal PSRAM.
- 7-inch 1024 × 600 RGB LCD, GT911 capacitive touch.
- Console and flashing on the CH343 UART port (115200 baud).

## Quick start

**Prerequisites**

- ESP-IDF **v5.5.4** installed at `C:\esp\v5.5.4`, with the Espressif PowerShell profile (`C:\Espressif\tools\Microsoft.v5.5.4.PowerShell_profile.ps1`). Do not use v6.0.
- Windows PowerShell 5.1. Run the scripts from there, not from Git Bash.
- For host tests only: gcc, cmake and ninja (see `tools/test.ps1`).

**Build and flash**

```powershell
.\tools\build.ps1                      # build
.\tools\build.ps1 -Flash -Port COMx    # build, flash and open the serial monitor
```

Use the CH343 UART port for `COMx`. See [docs/BUILD.md](docs/BUILD.md) for clean builds, tests and troubleshooting.

**First boot**

1. The panel starts in setup mode and shows a network named `Porssi-Setup-XXXX` with its password.
2. Join that network with a phone. The setup page opens; otherwise browse to `http://192.168.4.1`.
3. Enter the home Wi-Fi, the Shelly Cloud server and authorization key, and up to four plugs (name and device ID). Press **Testaa yhteys**, then **Tallenna**.
4. The panel restarts and connects. The full steps, with the Finnish screens, are in [docs/USER_GUIDE.md](docs/USER_GUIDE.md).

Secrets (Wi-Fi password, Shelly key, setup PIN) are stored in plain NVS flash, without flash encryption. They are never sent back to a browser or written to the log.

## Documentation

| Document | Contents |
|---|---|
| [docs/USER_GUIDE.md](docs/USER_GUIDE.md) | User guide for the panel (Finnish) |
| [docs/BUILD.md](docs/BUILD.md) | Build, flash, host tests, self-test image, UI demo, troubleshooting |
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | Design, runtime model, interface contracts |
| [docs/TASKS.md](docs/TASKS.md) | Work plan and hardware-test results |
| [docs/HW-TEST.md](docs/HW-TEST.md) | Hardware test checklist |
| [docs/ui-mockup.html](docs/ui-mockup.html) | Approved screen mockup and Finnish texts |
| [docs/hardware-setup.md](docs/hardware-setup.md) | Original board bring-up notes (background only) |
| [main/web/README.md](main/web/README.md) | Setup web page and its API |
| `components/*/README.md` | Notes per component (board, prices, control, shelly, settings, net) |

## Project layout

```
components/   board, common, control, net, prices, settings, shelly (pure C parts are host-tested)
main/         app, setup web server (web/), UI (ui/, fonts/)
test/host/    PC unit tests (Unity)
test/target/  throwaway compile-check and demo projects
tools/        build.ps1, test.ps1
docs/         documentation
```
