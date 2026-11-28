# Build, flash and test

Firmware `porssi_panel` (version in `version.txt`) for the Waveshare ESP32-S3-Touch-LCD-7B, built with ESP-IDF v5.5.4.

## 1. Prerequisites

- ESP-IDF **v5.5.4** at `C:\esp\v5.5.4`. Never use v6.0.
- The Espressif PowerShell profile `C:\Espressif\tools\Microsoft.v5.5.4.PowerShell_profile.ps1`, with the xtensa-esp-elf 14.2 toolchain for the ESP32-S3 (`idf_tools.py install --targets esp32s3`).
- **Windows PowerShell 5.1**, not Git Bash. Run every script below from the project root.
- Host tests also need gcc, cmake 3.30.2 and ninja 1.12.1; the paths are set in `tools\test.ps1`.

## 2. Build

```powershell
powershell -ExecutionPolicy Bypass -File tools\build.ps1
```

or, from the project root in PowerShell, `.\tools\build.ps1`. The script loads the profile, checks that the active IDF is 5.5.x, adds the xtensa toolchain to `PATH` if needed, and runs `idf.py -B build build`. The build folder is `build\`.

## 3. Configuration: sdkconfig.defaults and sdkconfig

- `sdkconfig.defaults` is the project configuration that is kept in git. Change settings here.
- `sdkconfig` is the generated, local configuration. **It overrides `sdkconfig.defaults`.** It is git-ignored.
- After editing `sdkconfig.defaults`, delete `sdkconfig` or the change does not reach the build. The easiest way is a clean build (below).
- To change one value interactively: `idf.py -B build menuconfig`, then save. The change goes to `sdkconfig`, not to `sdkconfig.defaults`.

## 4. Clean build

```powershell
.\tools\build.ps1 -Clean
```

`-Clean` deletes `build\` and `sdkconfig`, then builds. Use it after any change to `sdkconfig.defaults` and after changing the pin map or the LCD timing.

## 5. Flash and serial monitor

The board is flashed and monitored through the CH343 UART port (the USB port labelled UART, console 115200 baud).

```powershell
.\tools\build.ps1 -Flash -Port COMx
```

This builds, flashes and opens `idf.py monitor`. Leave the monitor with Ctrl+].

To erase the stored settings (Wi-Fi, Shelly, plugs, night mode) and start in setup mode:

```powershell
. C:\Espressif\tools\Microsoft.v5.5.4.PowerShell_profile.ps1
idf.py -p COMx erase-flash
```

Then flash again with `.\tools\build.ps1 -Flash -Port COMx`.

## 6. Host tests

```powershell
powershell -ExecutionPolicy Bypass -File tools\test.ps1
powershell -ExecutionPolicy Bypass -File tools\test.ps1 -Filter settings
```

- `-Filter` is a ctest regular expression. It selects tests by name, e.g. `-Filter ctl` or `-Filter "prices|settings"`.
- The script configures `test\host\build` on first use, builds the host tests with `-Wall -Wextra -Werror`, runs ctest, and then runs the **text-encoding check**.
- The text-encoding check scans `components\` and `main\` (`*.c`, `*.h`, `*.html`, excluding the generated `fonts\` folder) for double-encoded UTF-8: a Finnish letter shown as two characters (a Latin-1 letter followed by a symbol), or the en dash shown with a C1 control character. If it finds one, the run fails and lists the files. Fix the file so that ä, ö, å, – and ≤ are plain UTF-8 characters.
- Parallel work: a separate build folder per task, as in `ARCHITECTURE.md` §3, e.g. `cmake -S test\host -B test\host\build-<task> -G Ninja -DCMAKE_C_COMPILER=gcc`.

## 7. Hardware self-test image

`sdkconfig.selftest` turns on the board self-test (`CONFIG_PS_SELFTEST=y`). It runs before the application: colours, red/green/blue/grey gradients, single red data lines, backlight, touch. It takes about 2 minutes. Use it only to check a board or a pin map. Then build the normal firmware again.

The image is layered on `sdkconfig.defaults`, in its own build folder (as in the file header):

```powershell
. C:\Espressif\tools\Microsoft.v5.5.4.PowerShell_profile.ps1
idf.py -B build-selftest -D SDKCONFIG=build-selftest/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.selftest" build
idf.py -B build-selftest -p COMx flash monitor
```

`tools\build.ps1` does not build this image; run `idf.py` directly. Because `SDKCONFIG` points to `build-selftest\sdkconfig`, the normal `sdkconfig` is not touched.

**What to watch** (the UART log gives one `STEP` line per step and a summary; the screen turns green when no step failed, red otherwise):

| Step | Correct | Wrong result |
|---|---|---|
| Boot log | PSRAM about 8 MB | About 2 MB: PSRAM not in octal mode |
| `i2c` / `ioext` | `PASS 0x24 answered` | No ACK: wiring or wrong board |
| `lcd_init` | `PASS panel started` | Panel creation error: PSRAM or a pin conflict |
| Colours | Pure red, green, blue, white, black | Red dark or wrong: pin map (try the other one). Red and blue swapped: channel order |
| Gradients | Four smooth bands, every step visible | Red band with missing steps: R0/R1 on the wrong pin |
| Red lines | Each step about twice as bright as the previous | A step as dark as the one before: that line is on the wrong pin |
| Picture | Image stable | Black or rolling picture: VSYNC on the wrong pin |
| Backlight | Smooth dimming to 10 % and back | No change: IO extension / PWM |
| `touch_init` | `GT911 at 0x5D` (or 0x14) | `not found`: reset or INT wiring |
| Touch | White square under the finger, corners reach the edges | Mirrored or swapped: `mirror_x`, `mirror_y`, `swap_xy` in `brd_touch.c` |
| Summary | `0 failed step(s)` | Any failed step: see the table above |

Also watch for drift (the image shifting sideways or by 10 rows). If it occurs, raise `BRD_LCD_BOUNCE_ROWS` to 20 or lower `BRD_LCD_PCLK_MHZ`.

### Pin map and timing options

Options are in `components/board/Kconfig` (menu *Board (Waveshare ESP32-S3-Touch-LCD-7B)*). Details are in `components/board/README.md`.

| Symbol | Default | Meaning |
|---|---|---|
| `CONFIG_PS_SELFTEST` | n | Run the board self-test at boot |
| `CONFIG_BRD_PINMAP_NAV` / `CONFIG_BRD_PINMAP_PORSSISAHKO` | NAV | RGB red data lines and VSYNC. NAV: R0..R4 = GPIO 1, 2, 42, 41, 40, VSYNC = GPIO 3. PORSSISAHKO: R0..R4 = GPIO 2, 3, 42, 41, 40, VSYNC = GPIO 6 |
| `CONFIG_BRD_LCD_TIMING_VENDOR` / `CONFIG_BRD_LCD_TIMING_PORSSISAHKO` | VENDOR | Porch and sync timing set. Try the pin map first |
| `CONFIG_BRD_LCD_PCLK_MHZ` | 21 in Kconfig, **24 in `sdkconfig.defaults`** | Pixel clock. 24 MHz needs PSRAM at 120 MHz. Lower it if the picture flickers |
| `CONFIG_BRD_LCD_BOUNCE_ROWS` | 10 | Bounce buffer rows. Try 20 if the image drifts |
| `CONFIG_BRD_LCD_ISR_CORE` | 1 | Core for the RGB interrupts |

**HW-1 result (2026-11-25):** the NAV pin map and the VENDOR timing are correct for the owner's panel, so the project keeps them as defaults. Only change them if a new board or panel shows the symptoms above.

To switch the pin map: in `sdkconfig.defaults` replace `CONFIG_BRD_PINMAP_NAV=y` with `CONFIG_BRD_PINMAP_PORSSISAHKO=y`, then run `.\tools\build.ps1 -Clean`. The boot log names the active setting (`RGB panel up: ... pin map NAV (...)`).

## 8. UI demo build

`test\target\t7` is a standalone IDF project that runs the real UI with fake data. It is for looking at screens and does not touch the firmware.

```powershell
powershell -ExecutionPolicy Bypass -File test\target\t7\build.ps1 [-Plugs 1..4] [-Scenario 0..3] [-Speed n] [-Clean]
```

| Option | Default | Meaning |
|---|---|---|
| `-Plugs` | 1 | Number of demo plugs (1 to 4) |
| `-Scenario` | 0 | 0 normal, 1 setup mode, 2 start-up screen (no time yet), 3 plug 1 offline |
| `-Speed` | 1 | Passed to the build as `T7_SPEED` (meaning: see `test\target\t7\CMakeLists.txt`) |
| `-Clean` | | Delete the demo build folder and its `sdkconfig` first |

The output goes to `test\target\t7\build-t7`. The script only builds; flash the demo with `idf.py -C test\target\t7 -B test\target\t7\build-t7 -p COMx flash monitor`.

## 9. Regenerating the fonts

The UI fonts (`main\ui\fonts\ps_ui_*.c`, `ps_num_96.c`) are generated C files and are committed, so a normal build needs neither node nor the font sources. To change a glyph set or a size, follow `main\ui\fonts\README.md`:

```powershell
powershell -ExecutionPolicy Bypass -File main\ui\fonts\gen_fonts.ps1
```

This needs node and npm (`npx lv_font_conv` is downloaded on first use). The script downloads the Inter and Noto Sans Math packages into `%TEMP%\ps_fontsrc` (or `-Src <dir>`). Commit the regenerated C files.

## 10. Troubleshooting

| Symptom | Cause and fix |
|---|---|
| `Wrong ESP-IDF active` / `IDF_PATH` does not contain 5.5 | The profile loaded another IDF. Install or use v5.5.4 at `C:\esp\v5.5.4`. Never v6.0. Open a new PowerShell and run the build again |
| `xtensa-esp-elf 14.2 missing` | Run `idf_tools.py install --targets esp32s3` from the v5.5.4 environment |
| Flash fails, port busy or access denied | Another program has the COM port open: close the serial monitor, another terminal or the IDF monitor. Check the COM number of the CH343 port in Device Manager |
| Changes to `sdkconfig.defaults` have no effect | `sdkconfig` overrides the defaults. Run `.\tools\build.ps1 -Clean` |
| `idf.py` fails when started from Git Bash | Git Bash is not supported for the build. Run `tools\build.ps1` from Windows PowerShell 5.1 |
| Log line `touch recovery #N after M read errors: bus reset ..., GT911 ...` (tag `brd_touch`) | The I2C bus stalled and the driver reset it and re-initialised the GT911 (in HW-1 the bus got stuck after init). A single line is handled by the driver. Repeated lines: keep the log and report it |
| No picture (backlight on, screen black or rolling) | Wrong pin map or VSYNC. Run the self-test image (section 7), then try `CONFIG_BRD_PINMAP_PORSSISAHKO` |
| Picture shifts or drifts | Raise `CONFIG_BRD_LCD_BOUNCE_ROWS` to 20 or lower `CONFIG_BRD_LCD_PCLK_MHZ` |
| `tools\test.ps1` fails with `'gcc' not found` (or cmake, ninja, ctest) | Install gcc (scoop) and check the cmake and ninja paths at the top of `tools\test.ps1` |
| Garbled ä, ö, å (two odd characters in their place) on the panel or in the test output | Double-encoded source text. `tools\test.ps1` fails with `double-encoded UTF-8 text in:` and lists the file. Re-type the text as plain UTF-8 |
| A flash HPM note appears in the boot log | Known; accepted in the HW-2 run (see `docs/TASKS.md`). Report it only if it comes with errors |
