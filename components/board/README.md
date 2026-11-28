# board (T2)

Board support for the Waveshare ESP32-S3-Touch-LCD-7B. Prefix `brd_`, header `include/brd.h`.
Copied from esp32-nav-display and trimmed: no microSD, CAN or buzzer. ESP-IDF 5.5 new-style drivers
(`i2c_master`, `esp_lcd_rgb_panel`, `esp_lcd_touch_gt911`).

## API

| Area | Functions |
|---|---|
| Whole board | `brd_init()` (I2C, IO extension, LCD + backlight, touch) |
| I2C | `brd_i2c_init()`, `brd_i2c_bus()` (shared bus, SDA 8 / SCL 9) |
| IO extension 0x24 | `brd_ioext_init/set/get/adc_read`, `brd_backlight_set(0..100)`, `brd_backlight_get()` |
| LCD | `brd_lcd_init()`, `brd_lcd_panel()`, `brd_lcd_draw(x0,y0,x1,y1,rgb565*)`, `brd_lcd_fill(x,y,w,h,c)`, `BRD_RGB565(r,g,b)` |
| Touch | `brd_touch_init()`, `brd_touch_get(&x,&y)` (polling, true while touched; recovers a stuck bus/GT911 by itself after 10 read errors, retries back off 2 s → 60 s until a read works), `brd_touch_i2c_addr()` |
| Self-test | `brd_selftest_run()` |

Notes:

- Backlight: 0 % switches IO2 off, 1..100 % switches it on and writes PWM register 0x05 (inverted register, clamped to 3..97 %).
- `brd_lcd_draw` copies into the active framebuffer. Two framebuffers live in PSRAM, plus a 10-row bounce buffer in internal SRAM. The LVGL port (`main/ui/ui_core.c`) uses both framebuffers directly.
- Panel byte order is plain RGB565 (R in the top 5 bits).
- IO-extension IO4 (was SD CS) and IO5 (was CAN select) are left high as in nav; nothing in this project uses them.

## Kconfig (`Board (Waveshare ESP32-S3-Touch-LCD-7B)`)

| Symbol | Default | Meaning |
|---|---|---|
| `PS_SELFTEST` | n | `main()` runs `brd_selftest_run()` before the application. |
| `BRD_PINMAP` | NAV | RGB pin map, see below. |
| `BRD_LCD_TIMING` | VENDOR | VENDOR = Waveshare set (HPW162 HBP152 HFP48 / VPW45 VBP13 VFP3, PCLK falling). PORSSISAHKO = esp32-porssisahko set (HPW48 HBP128 HFP40 / VPW3 VBP45 VFP13, active-high syncs, PCLK rising). |
| `BRD_LCD_PCLK_MHZ` | 21 (Kconfig) / **24 in sdkconfig.defaults** | Pixel clock. 24 MHz needs PSRAM at 120 MHz. The Arduino project ran 12 MHz. |
| `BRD_LCD_BOUNCE_ROWS` | 10 | Bounce buffer rows. Try 20 if the image drifts. |
| `BRD_LCD_ISR_CORE` | 1 | Core for the RGB interrupts (the UI runs on core 1, Wi-Fi/lwIP on core 0). |

## Pin maps (`BRD_PINMAP`)

Only the red data lines and VSYNC differ between the two earlier projects; everything else is identical.

| Function | NAV (default) | PORSSISAHKO |
|---|---|---|
| RGB R0..R4 | **1, 2**, 42, 41, 40 | **2, 3**, 42, 41, 40 |
| VSYNC | **3** | **6** |
| RGB B0..B4 | 14, 38, 18, 17, 10 | same |
| RGB G0..G5 | 39, 0, 45, 48, 47, 21 | same |
| HSYNC / DE / PCLK | 46 / 5 / 7 | same |
| I2C | SDA 8, SCL 9 (0x24 IO extension, 0x5D or 0x14 GT911) | same |
| Touch | INT GPIO4, reset IO1 (expander) | same |
| IO extension | IO1 touch reset, IO2 backlight enable, IO3 LCD reset, IO6 LCD VDD | same |
| Console | UART0 GPIO43/44 (CH343 USB port) | same |

The PORSSISAHKO column comes from `esp32-porssisahko` (`config.h`: LCD_R3..R7 = 2,3,42,41,40; LCD_VSYNC = 6),
whose naming is 8-bit-channel bit numbers (R3 = RGB565 R0). Both maps cannot be right for the same board
revision: one of GPIO1/GPIO2/GPIO3/GPIO6 is VSYNC or a red line, depending on the map.

### How to switch

1. Set the choice in `sdkconfig.defaults`: replace `CONFIG_BRD_PINMAP_NAV=y` by `CONFIG_BRD_PINMAP_PORSSISAHKO=y`
   (and drop the `# ... is not set` line for it). The PORSSISAHKO timing set (`CONFIG_BRD_LCD_TIMING_PORSSISAHKO=y`) is
   a separate choice; try the pin map first, then the timing if the picture is unstable.
2. Delete `sdkconfig` (or `tools\build.ps1 -Clean`), because it overrides the defaults.
3. Or use `idf.py menuconfig` -> Board -> RGB panel pin map.

The boot log names the active setting: `RGB panel up: ... timing vendor, pin map NAV (...)`.

## Self-test checklist (owner)

Enable `CONFIG_PS_SELFTEST=y` (menuconfig: Board -> Run the board self-test at boot). Flash through the CH343 UART port and watch
the UART log: one `STEP` line per step, a summary at the end; the screen turns green (0 failed steps) or red.

| Step | What you should see | Wrong result means |
|---|---|---|
| Boot log | `PSRAM free ... of 8xxxxxx` (about 8 MB) | About 2 MB: PSRAM not in octal mode; framebuffer allocation fails. |
| i2c / ioext | `PASS 0x24 answered`, ADC raw value logged | No ACK: SDA/SCL or wrong board. |
| lcd_init | `PASS panel started` | `esp_lcd_new_rgb_panel` error: PSRAM or a pin conflict. |
| Colors (5 x 2 s) | Pure red, green, blue, white, black | Red dark/blue-ish or nothing but backlight: wrong pin map (try the other one) or timing. Red/blue exchanged: channel order. White tinted: a data line is stuck. |
| Gradients (8 s) | Four bands: red (32 steps), green (64), blue (32), grey (32), every step visible and monotonic | Red band missing fine steps or coloured grey band: R0/R1 on the wrong pin, i.e. wrong `BRD_PINMAP`. Green with 32 steps: G0 (GPIO39). |
| Red lines (5 x 1.5 s) | Full-screen red, one data line at a time: R0 almost black, each next step about twice as bright, R4 bright red | A step as dark as the previous one or a different colour: that line is on the wrong pin (R0/R1 in a wrong pin map). |
| No picture / picture rolling | Backlight on but no image or a vertical roll | VSYNC on the wrong pin (NAV 3 vs PORSSISAHKO 6): switch the pin map. |
| Backlight (about 6 s) | White screen dims smoothly to 10 % and back | No change: IO2/PWM register protocol. |
| touch_init | `GT911 at 0x5D` (or 0x14) | `not found`: reset (IO1) or INT wiring. |
| Touch (20 s) | White 24 px square under the finger; corners reach about x 0/1023, y 0/599 | Mirrored or swapped: set `mirror_x/mirror_y/swap_xy` in `brd_touch.c`. No events: INT or I2C. |
| Summary | `0 failed step(s)`, heap lines for internal and PSRAM free | |

Also watch for **drift** (the image shifting sideways or by 10 rows) while the self-test runs; if it shows, raise `BRD_LCD_BOUNCE_ROWS` to 20 or lower `BRD_LCD_PCLK_MHZ`.
