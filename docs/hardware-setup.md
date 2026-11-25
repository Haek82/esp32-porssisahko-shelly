# Waveshare ESP32-S3-Touch-LCD-7B — Hardware Bring-Up Notes

Reference notes for getting the **Waveshare ESP32-S3-Touch-LCD-7B** display up and running from scratch with PlatformIO + Arduino framework. Captures the gotchas that took hours to find the first time so the next project is a 10-minute job.

> Board: [`ESP32-S3-Touch-LCD-7B`](https://www.waveshare.com/wiki/ESP32-S3-Touch-LCD-7B) — 7" 1024×600 IPS, 16-bit parallel RGB, GT911 touch, CH422G IO expander, 16 MB QIO flash, 8 MB OPI PSRAM.

---

## TL;DR — What works

- **Library**: [Arduino_GFX](https://github.com/moononournation/Arduino_GFX) (`moononournation/GFX Library for Arduino @ ^1.5.0`). It wraps ESP-IDF's well-tested `esp_lcd_rgb_panel` driver.
- **No SPI/ST7701 init needed**. The panel powers up in RGB mode once CH422G releases the reset.
- **Sync polarities are active-high** (`hsync_polarity = 1`, `vsync_polarity = 1`) — different from many sample configs.
- **PCLK active edge: rising** (`pclk_active_neg = 0`).
- **Pixel clock 12 MHz** is rock-solid; higher works but increases the chance of FIFO underruns.
- **Bounce buffer enabled** (`bounce_buffer_size_px = 10240`, i.e. 10 rows) to avoid jitter when WiFi/HTTP shares PSRAM bandwidth.
- **`qio_opi` memory type** — flash is QIO, PSRAM is octal (OPI).

The whole working snippet:

```cpp
Arduino_ESP32RGBPanel *rgbpanel = new Arduino_ESP32RGBPanel(
    LCD_DE, LCD_VSYNC, LCD_HSYNC, LCD_PCLK,
    LCD_R3, LCD_R4, LCD_R5, LCD_R6, LCD_R7,                    // R0..R4
    LCD_G2, LCD_G3, LCD_G4, LCD_G5, LCD_G6, LCD_G7,            // G0..G5
    LCD_B3, LCD_B4, LCD_B5, LCD_B6, LCD_B7,                    // B0..B4
    1 /*hsync_pol*/, 40 /*hfp*/, 48 /*hpw*/, 128 /*hbp*/,
    1 /*vsync_pol*/, 13 /*vfp*/,  3 /*vpw*/,  45 /*vbp*/,
    0 /*pclk_active_neg*/, 12000000L /*prefer_speed*/,
    false /*useBigEndian*/, 0 /*de_idle_high*/, 0 /*pclk_idle_high*/,
    SCR_W * 10 /*bounce_buffer_size_px*/);

Arduino_RGB_Display *gfx = new Arduino_RGB_Display(SCR_W, SCR_H, rgbpanel);
```

---

## Pin Map

All pin numbers are ESP32-S3 GPIO numbers, taken from the board schematic on Waveshare's wiki.

### 16-bit Parallel RGB Bus

| Signal | GPIO | Signal | GPIO | Signal | GPIO |
|---|---|---|---|---|---|
| **PCLK** | 7 | **DE** | 5 | | |
| **VSYNC** | 6 | **HSYNC** | 46 | | |
| R0 (R3) | 2 | G0 (G2) | 39 | B0 (B3) | 14 |
| R1 (R4) | 3 | G1 (G3) | 0 | B1 (B4) | 38 |
| R2 (R5) | 42 | G2 (G4) | 45 | B2 (B5) | 18 |
| R3 (R6) | 41 | G3 (G5) | 48 | B3 (B6) | 17 |
| R4 (R7) | 40 | G4 (G6) | 47 | B4 (B7) | 10 |
| | | G5 (G7) | 21 | | |

> The panel name uses 8-bit channel bit numbering (R3..R7, G2..G7, B3..B7 → upper 5/6/5 bits of an 8-bit value); Arduino_GFX wants RGB565 bit numbering (R0..R4, G0..G5, B0..B4). They're the same physical wires, just renamed. **R0/G0/B0 = LSB.**

### I2C Bus (shared)

| Signal | GPIO |
|---|---|
| SDA | 8 |
| SCL | 9 |

Devices on the bus:
- **CH422G IO expander** at `0x24` — drives LCD reset and backlight
- **GT911 touch controller** at `0x5D` (alt: `0x14` — depending on INT level during reset; this firmware auto-detects on boot)

### Other

| Signal | GPIO | Notes |
|---|---|---|
| Touch INT | 4 | NLCTP0IRQ on schematic |
| Touch RST | — | managed by CH422G expander, not exposed on a GPIO |
| Backlight | — | bit 4 of CH422G OC register |
| LCD RESET | — | bit 3 of CH422G OC register |
| UART0 RX | 44 | CH343 USB-UART bridge → COM port for serial monitor |
| UART0 TX | 43 | same |

GPIO 11 and 12 are also routed (originally for an ST7701 SPI init), but **not needed** for this panel — leave them unconnected from the LCD path.

---

## Boot Sequence

The order matters. Get this wrong and the display stays dark.

```
1. Serial.begin(...)         // optional, on UART0 GPIO 44/43
2. ch422g_init()             // I2C: enable outputs, release LCD reset, turn backlight on
3. gfx->begin()              // sets up esp_lcd_rgb_panel + allocates 1.17 MB framebuffer in PSRAM
4. gfx->fillScreen(BLACK)    // draw something
```

### CH422G Init (verbatim from this project)

The CH422G uses a register-then-value 2-byte I2C write, not the more common register-as-address scheme.

```cpp
Wire.begin(I2C_SDA, I2C_SCL);
Wire.setClock(100000);
delay(50);

// Output Enable register (0x03) — enable all 8 outputs
Wire.beginTransmission(0x24);
Wire.write(0x03);
Wire.write(0xFF);
Wire.endTransmission();
delay(5);

// Output Control register (0x02) — pull all outputs low to assert LCD reset
Wire.beginTransmission(0x24);
Wire.write(0x02);
Wire.write(0x00);
Wire.endTransmission();
delay(20);                   // hold reset low

// Output Control register (0x02) — release reset, enable backlight (bit 4)
Wire.beginTransmission(0x24);
Wire.write(0x02);
Wire.write(0xFF);
Wire.endTransmission();
delay(100);                  // let panel settle before RGB clock starts
```

Bit assignments inside the OC register (verify against your schematic):
- bit 3 = LCD RESET (active low)
- bit 4 = backlight (active high)

---

## platformio.ini Essentials

```ini
[env:waveshare-esp32s3-lcd-7b]
platform  = espressif32
board     = esp32-s3-devkitc-1
framework = arduino

board_build.mcu                    = esp32s3
board_build.f_cpu                  = 240000000L
board_build.f_flash                = 80000000L
board_build.flash_mode             = qio
board_build.arduino.memory_type    = qio_opi   ; QIO flash + 8 MB OPI PSRAM (REQUIRED)
board_upload.flash_size            = 16MB
board_build.partitions             = huge_app.csv

build_flags =
    -DBOARD_HAS_PSRAM
    -DARDUINO_USB_CDC_ON_BOOT=0
    -DARDUINO_USB_MODE=1

lib_deps =
    moononournation/GFX Library for Arduino @ ^1.5.0
```

> **`memory_type = qio_opi` is mandatory.** With `qio_qspi` (default) PSRAM enumerates as ~2 MB and the framebuffer allocation fails silently.

> **`huge_app.csv` partition** — a 1.17 MB framebuffer plus WiFi stack pushes the binary past the default 1.4 MB partition; `huge_app` raises it to 3 MB.

---

## Gotchas (in order of how much time they cost)

### 1. LovyanGFX's RGB driver doesn't work on this board

`Panel_RGB` + `Bus_RGB` for ESP32-S3 in LovyanGFX 1.2.x has a custom DMA/LCD_CAM setup that, on this panel, only delivers the first ~2 rows per frame (the LCD then repeats them to fill the screen). Full-screen fills appear correct because every row is the same colour; partial draws (text, fillRect) silently disappear.

**Fix:** use Arduino_GFX, which delegates to ESP-IDF's `esp_lcd_rgb_panel` driver.

### 2. Sync polarities are 1, not 0

Many ST7701/RGB panel sample configs use `hsync_polarity = 0, vsync_polarity = 0`. This panel needs **both polarities = 1** (active high). With them at 0, ESP-IDF starts the RGB clock fine and the framebuffer is correctly written, but the panel never syncs — screen stays black.

### 3. Pin mapping: R0 is the LSB

Arduino_GFX's constructor wants `r0..r4` where `r0` is the LSB of the 5-bit red channel. The Waveshare schematic labels these `R3..R7` (upper bits of an 8-bit red). They're the same lines: `R3 → R0`, `R7 → R4`. Same for green (`G2..G7 → G0..G5`) and blue (`B3..B7 → B0..B4`).

If you map them backwards (R7 → R0), red gradients invert and white looks pink.

### 4. PSRAM bandwidth contention causes left-shifted jitter

When WiFi or HTTPS bursts hit PSRAM at the same time the LCD scanout is reading from it, the GDMA FIFO underruns and a few pixels get dropped — visible as a horizontal twitch or shift to the left. **Fix: enable the bounce buffer.** ESP-IDF allocates a small SRAM buffer that's refilled from PSRAM in big chunks, so the LCD scanout itself is never competing with PSRAM accesses.

```cpp
// ...constructor params...
SCR_W * 10 /*bounce_buffer_size_px — 10 rows*/);
```

10 rows (10 240 px × 2 B = 20 KB) is plenty. 20 rows costs more SRAM but is even calmer.

### 5. 12 MHz pclk is fine, faster needs care

A spec-perfect 1024×600 @ 60 Hz needs ~51 MHz. ESP32-S3 can drive that, but PSRAM bandwidth becomes the bottleneck. **12 MHz gives ~16 fps which is invisibly smooth for static UIs.** If you push beyond ~30 MHz you may see jitter even with the bounce buffer; back off.

### 6. The framebuffer must be in PSRAM

1024 × 600 × 2 bytes = 1.17 MB. Internal SRAM (~320 KB free) is way too small. ESP-IDF's `esp_lcd_rgb_panel` allocates from PSRAM automatically when the right caps are set (handled inside `Arduino_ESP32RGBPanel::begin`).

### 7. No SPI init for the panel

Despite the README on the Waveshare wiki mentioning ST7701, this particular panel powers up in RGB-direct mode after the CH422G reset pulse. Sending ST7701 init commands over the GPIO11/12 SPI is **harmless on the panel** but makes some sample configs fail because they assume an init sequence is required.

If you ever swap the board for one that genuinely needs ST7701 init, Arduino_GFX has built-in sequences (`st7701_type1_init_operations` … `type9`) — pass them with an `Arduino_SWSPI` bus to `Arduino_RGB_Display`'s constructor.

### 8. GT911 point 1 starts at `0x814F`, not `0x8150`

Several online examples — and a first read of the Goodix datasheet — make it look like the touch point block lives at `0x8150`. It doesn't. The 8-byte block per point is:

| Offset | Size | Field |
|---|---|---|
| `0x814F` | 1 | track ID |
| `0x8150` | 2 | X (LE) |
| `0x8152` | 2 | Y (LE) |
| `0x8154` | 2 | size (LE) |
| `0x8156` | 1 | reserved |

If you read from `0x8150` and discard the first byte as "track ID", every byte is off by one — coords come back as nonsense values like `x=12289, y=6144` regardless of where you tap. Read from `0x814F`, consume the track ID, then the coords. After reading, write `0x00` to `0x814E` so the chip latches the next event.

### 9. Serial uses UART0 on GPIO 44/43

USB CDC is intentionally **disabled** in `build_flags` (`ARDUINO_USB_CDC_ON_BOOT=0`) because the on-board CH343 USB-to-UART bridge is connected to UART0. Use the COM port that appears for the CH343 (typically COM7 / `/dev/ttyACM*` on Linux):

```cpp
Serial.begin(115200, SERIAL_8N1, /*RX=*/44, /*TX=*/43);
```

The board has two USB ports (UART1 and UART2 selectable via switch). UART0 / CH343 is the one you want for both flashing and monitoring.

---

## Verifying the Bring-Up

Quick checks if the display is dark:

1. **Serial says "PSRAM size : 8388608 bytes".** If it says ~2 MB, your PlatformIO config is missing `qio_opi` — fix it before debugging anything else.
2. **`gfx->begin()` returns true.** If false, RGB panel init failed (usually a pin conflict or PSRAM allocation failure).
3. **Backlight is on.** Hold a phone flashlight at an angle to the LCD — if you can see *something* (even faint), the panel is alive and it's a sync/data issue. If totally dark, suspect the CH422G OC register / bit 4.
4. **Try `gfx->fillScreen(WHITE)` followed by a `delay(2000)`.** Any pattern that's not solid white means the framebuffer is being written but the panel isn't syncing — recheck `hsync_polarity` / `vsync_polarity`.
5. **Lower the pclk to 8 MHz.** If a slower clock makes things visible, you have a throughput problem (raise the bounce buffer or memory type).

---

## Useful References

- Board wiki & schematic: https://www.waveshare.com/wiki/ESP32-S3-Touch-LCD-7B
- ESP-IDF RGB panel docs: https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-reference/peripherals/lcd/rgb_lcd.html
- Arduino_GFX RGB examples: `examples/PDQgraphicstest/Arduino_GFX_dev_device.h` inside the library
- ST7701 datasheet (if you ever need real init): search "ST7701S datasheet"
