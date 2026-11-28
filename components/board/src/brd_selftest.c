/* Board self-test (no LVGL). Visual steps log "DONE" because only the owner can judge them;
 * measurable steps (i2c, ioext, init, touch) log PASS/FAIL. See components/board/README.md. */
#include "brd.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "selftest";

#define MAX_STEPS 16
static struct {
    const char *name;
    const char *verdict;
    bool ok;
} s_steps[MAX_STEPS];
static int s_nsteps;
static int s_nfail;

static void report(const char *name, bool ok, const char *verdict)
{
    if (s_nsteps < MAX_STEPS) {
        s_steps[s_nsteps].name = name;
        s_steps[s_nsteps].ok = ok;
        s_steps[s_nsteps].verdict = verdict;
        s_nsteps++;
    }
    if (!ok) {
        s_nfail++;
    }
    if (ok) {
        ESP_LOGI(TAG, "STEP %-14s %s", name, verdict);
    } else {
        ESP_LOGE(TAG, "STEP %-14s FAIL %s", name, verdict);
    }
}

static void log_heap(const char *when)
{
    ESP_LOGI(TAG, "heap %s: internal free %u (largest %u, min %u), PSRAM free %u of %u", when,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
             (unsigned)heap_caps_get_total_size(MALLOC_CAP_SPIRAM));
}

static void step_colors(void)
{
    static const struct {
        const char *n;
        uint16_t c;
    } cols[] = {
        {"red", BRD_RGB565(255, 0, 0)},     {"green", BRD_RGB565(0, 255, 0)}, {"blue", BRD_RGB565(0, 0, 255)},
        {"white", BRD_RGB565(255, 255, 255)}, {"black", BRD_RGB565(0, 0, 0)},
    };
    bool ok = true;
    for (size_t i = 0; i < sizeof cols / sizeof cols[0]; i++) {
        ESP_LOGI(TAG, "full screen %s", cols[i].n);
        if (brd_lcd_fill(0, 0, BRD_LCD_W, BRD_LCD_H, cols[i].c) != ESP_OK) {
            ok = false;
        }
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
    report("colors", ok, ok ? "DONE (owner: red/green/blue/white/black pure?)" : "draw error");
}

static void step_gradients(void)
{
    uint16_t *row = heap_caps_malloc(BRD_LCD_W * sizeof(uint16_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!row) {
        report("gradients", false, "no memory");
        return;
    }
    const int band_h = BRD_LCD_H / 4;
    bool ok = true;
    for (int band = 0; band < 4; band++) {
        for (int x = 0; x < BRD_LCD_W; x++) {
            int v5 = (x * 32) / BRD_LCD_W; /* 0..31, 32 steps of 32 px */
            int v6 = (x * 64) / BRD_LCD_W; /* 0..63, 64 steps of 16 px: covers all 6 green bits */
            uint16_t c;
            switch (band) {
            case 0: c = (uint16_t)(v5 << 11); break;       /* red   */
            case 1: c = (uint16_t)(v6 << 5); break;        /* green */
            case 2: c = (uint16_t)v5; break;               /* blue  */
            default: c = (uint16_t)((v5 << 11) | (v5 << 6) | v5); break; /* grey */
            }
            row[x] = c;
        }
        for (int y = band * band_h; y < (band + 1) * band_h; y++) {
            if (brd_lcd_draw(0, y, BRD_LCD_W, y + 1, row) != ESP_OK) {
                ok = false;
            }
        }
    }
    heap_caps_free(row);
    ESP_LOGI(TAG, "gradients: red(32) / green(64) / blue(32) / grey(32), top to bottom");
    vTaskDelay(pdMS_TO_TICKS(8000));
    report("gradients", ok, ok ? "DONE (owner: smooth steps, no banding jumps/missing steps?)" : "draw error");
}

/* One full-screen red value per data line R0..R4 (bit 11..15): shows which red line is wired
 * wrongly when the pin map is wrong (a swapped or missing line gives the wrong brightness or none). */
static void step_redbits(void)
{
    bool ok = true;
    for (int bit = 0; bit < 5; bit++) {
        ESP_LOGI(TAG, "red line R%d only (RGB565 bit %d)", bit, 11 + bit);
        ok &= brd_lcd_fill(0, 0, BRD_LCD_W, BRD_LCD_H, (uint16_t)(1u << (11 + bit))) == ESP_OK;
        vTaskDelay(pdMS_TO_TICKS(1500));
    }
    ESP_LOGI(TAG, "red lines: R0 almost black, brightness doubling each step up to R4 (bright red)");
    report("redbits", ok, ok ? "DONE (owner: 5 steps, each about twice as bright as the one before?)" : "draw error");
}

static void step_backlight(void)
{
    bool ok = true;
    brd_lcd_fill(0, 0, BRD_LCD_W, BRD_LCD_H, BRD_RGB565(255, 255, 255));
    for (int p = 100; p >= 10; p -= 5) {
        ok &= brd_backlight_set((uint8_t)p) == ESP_OK;
        vTaskDelay(pdMS_TO_TICKS(150));
    }
    for (int p = 10; p <= 100; p += 5) {
        ok &= brd_backlight_set((uint8_t)p) == ESP_OK;
        vTaskDelay(pdMS_TO_TICKS(150));
    }
    report("backlight", ok, ok ? "DONE (owner: smooth dim to 10 % and back)" : "I2C error");
}

static void step_touch(void)
{
    if (brd_touch_i2c_addr() == 0) {
        report("touch", false, "GT911 not initialised");
        return;
    }
    brd_lcd_fill(0, 0, BRD_LCD_W, BRD_LCD_H, 0);
    ESP_LOGI(TAG, "touch mode for 20 s: touch the screen, a white square follows; try all four corners");
    int64_t end = esp_timer_get_time() + 20LL * 1000000;
    int events = 0, last_x = -100, last_y = -100;
    int minx = 9999, maxx = -1, miny = 9999, maxy = -1;
    while (esp_timer_get_time() < end) {
        uint16_t x, y;
        if (brd_touch_get(&x, &y)) {
            events++;
            minx = x < minx ? x : minx;
            maxx = x > maxx ? x : maxx;
            miny = y < miny ? y : miny;
            maxy = y > maxy ? y : maxy;
            brd_lcd_fill(x - 12, y - 12, 24, 24, BRD_RGB565(255, 255, 255));
            if (abs((int)x - last_x) >= 16 || abs((int)y - last_y) >= 16) {
                ESP_LOGI(TAG, "touch x=%u y=%u", x, y);
                last_x = x;
                last_y = y;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    char msg[96];
    snprintf(msg, sizeof msg, "%d samples, x %d..%d, y %d..%d", events, events ? minx : 0, events ? maxx : 0,
             events ? miny : 0, events ? maxy : 0);
    report("touch", events > 0, events > 0 ? "PASS (owner: square under finger?)" : "FAIL no touch seen");
    static char rmsg[48];
    snprintf(rmsg, sizeof rmsg, "%u recovery(ies) during the touch step", (unsigned)brd_touch_recoveries());
    report("touch_recov", true, rmsg);
    ESP_LOGI(TAG, "touch summary: %s", msg);
}

int brd_selftest_run(void)
{
    s_nsteps = 0;
    s_nfail = 0;
    ESP_LOGI(TAG, "=== board self-test start ===");
    log_heap("at start");

    esp_err_t e = brd_i2c_init();
    report("i2c", e == ESP_OK, e == ESP_OK ? "PASS bus up" : "FAIL");
    e = (e == ESP_OK) ? brd_ioext_init() : e;
    report("ioext", e == ESP_OK, e == ESP_OK ? "PASS 0x24 answered" : "FAIL no ACK from 0x24");
    if (e == ESP_OK) {
        uint16_t adc = 0;
        if (brd_ioext_adc_read(&adc) == ESP_OK) {
            ESP_LOGI(TAG, "ioext ADC raw = %u", adc);
        }
    }
    bool lcd_ok = false;
    bool touch_ok = false;
    if (e == ESP_OK) {
        lcd_ok = brd_lcd_init() == ESP_OK;
        report("lcd_init", lcd_ok, lcd_ok ? "PASS panel started" : "FAIL (PSRAM/OPI? pins?)");
        touch_ok = brd_touch_init() == ESP_OK;
        report("touch_init", touch_ok, touch_ok ? "PASS GT911 found" : "FAIL GT911 not found");
    }
    log_heap("after init");

    if (lcd_ok) {
        step_colors();
        step_gradients();
        step_redbits();
        step_backlight();
        if (touch_ok) {
            step_touch();
        }
    }
    log_heap("at end");
    ESP_LOGI(TAG, "=== self-test summary ===");
    for (int i = 0; i < s_nsteps; i++) {
        ESP_LOGI(TAG, "%-14s %s  %s", s_steps[i].name, s_steps[i].ok ? "PASS" : "FAIL", s_steps[i].verdict);
    }
    ESP_LOGI(TAG, "=== self-test done: %d failed step(s) ===", s_nfail);
    if (lcd_ok) {
        brd_lcd_fill(0, 0, BRD_LCD_W, BRD_LCD_H, s_nfail ? BRD_RGB565(255, 0, 0) : BRD_RGB565(0, 128, 0));
    }
    return s_nfail;
}
