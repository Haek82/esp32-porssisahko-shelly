/* UI core: LVGL port on the RGB panel (direct mode, 2 PSRAM framebuffers, swap on the panel's
 * frame boundary), tick, UI task, ui_lock, touch. Adapted from esp32-nav-display (T30).
 *
 * Display sync (why not simply "wait for VSYNC"): the RGB driver reads the frame buffer through
 * a bounce buffer. esp_lcd_panel_draw_bitmap(panel, ..., one of the panel's own framebuffers)
 * only sets cur_fb_index; the bounce path picks it up when it has copied the LAST rows of the
 * frame being displayed (that is when on_frame_buf_complete fires, a few lines before VSYNC).
 * From that moment the old framebuffer is no longer read at all, so LVGL may draw into it.
 * Waiting for VSYNC instead would be too early in ~12 % of the frames. */
#include "ui_core.h"

#include <string.h>

#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "brd.h"
#include "ui_theme.h"

static const char *TAG = "ui";

#define UI_TASK_STACK 12288
#define UI_TASK_PRIO  5
#define UI_TASK_CORE  1
#define TOUCH_POLL_MS 30
#define LCD_RESTART_MS 5000
#define FB_BYTES (UI_W * UI_H * 2)

static SemaphoreHandle_t s_mtx;
static volatile bool s_ready;
static void (*s_build)(void);

static lv_display_t *s_disp;
static esp_lcd_panel_handle_t s_panel;
static SemaphoreHandle_t s_swap_sem;
static StaticSemaphore_t s_swap_sem_buf;

static volatile bool s_tpressed;
static volatile uint16_t s_tx, s_ty;

/* Night mode: backlight off after NIGHT_IDLE_MS without touch while s_night. All of it runs in the
 * UI task (touch poll and the 1 s ui_frame timer), so no locking is needed for these. */
#define NIGHT_IDLE_MS    60000
#define BACKLIGHT_NORMAL 100   /* what brd_lcd_init sets at start (the board clamps to 97 %) */
static bool s_night;           /* inside the night window (set by ui_screen_set_night_window) */
static bool s_dark;            /* backlight is off */
static bool s_swallow;         /* the wake-up touch is still down: keep it away from LVGL */
static int64_t s_last_touch_ms;

/* ---- Lock ------------------------------------------------------------------------ */
void ui_lock(void)   { if (s_mtx) xSemaphoreTakeRecursive(s_mtx, portMAX_DELAY); }
void ui_unlock(void) { if (s_mtx) xSemaphoreGiveRecursive(s_mtx); }
bool ui_ready(void)  { return s_ready; }

/* ---- Panel callback (ISR, IRAM) ---------------------------------------------------- */
static IRAM_ATTR bool on_frame_buf_complete(esp_lcd_panel_handle_t panel, const esp_lcd_rgb_panel_event_data_t *e, void *ctx)
{
    (void)panel; (void)e; (void)ctx;
    BaseType_t hp = pdFALSE;
    xSemaphoreGiveFromISR(s_swap_sem, &hp);
    return hp == pdTRUE;
}

/* ---- LVGL glue ------------------------------------------------------------------- */
static uint32_t tick_cb(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

static void lv_log_cb(lv_log_level_t level, const char *buf)
{
    (void)level;
    ESP_LOGW("lvgl", "%s", buf);
}

static void flush_cb(lv_display_t *d, const lv_area_t *area, uint8_t *px_map)
{
    (void)area;
    if (lv_display_flush_is_last(d)) {
        /* px_map is one of the panel's own framebuffers: this only switches the displayed buffer. */
        xSemaphoreTake(s_swap_sem, 0);                       /* drop a frame event that is already pending */
        esp_lcd_panel_draw_bitmap(s_panel, 0, 0, UI_W, UI_H, px_map);
        if (xSemaphoreTake(s_swap_sem, pdMS_TO_TICKS(150)) != pdTRUE) {
            ESP_LOGW(TAG, "panel did not report a frame end within 150 ms");
        }
    }
    lv_display_flush_ready(d);
}

static void indev_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    data->point.x = s_tx;
    data->point.y = s_ty;
    data->state = s_tpressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static bool init_display(void)
{
    s_panel = brd_lcd_panel();
    if (!s_panel) {
        ESP_LOGE(TAG, "no LCD panel: UI disabled");
        return false;
    }
    void *fb0 = NULL, *fb1 = NULL;
    if (esp_lcd_rgb_panel_get_frame_buffer(s_panel, 2, &fb0, &fb1) != ESP_OK || !fb0 || !fb1) {
        ESP_LOGE(TAG, "panel has no 2 framebuffers: UI disabled");
        return false;
    }
    memset(fb1, 0, FB_BYTES);          /* fb0 was cleared by brd_lcd_init */

    s_swap_sem = xSemaphoreCreateBinaryStatic(&s_swap_sem_buf);
    const esp_lcd_rgb_panel_event_callbacks_t cbs = {
        .on_frame_buf_complete = on_frame_buf_complete,
    };
    esp_err_t e = esp_lcd_rgb_panel_register_event_callbacks(s_panel, &cbs, NULL);
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "panel callbacks: %s", esp_err_to_name(e));
        return false;
    }

    s_disp = lv_display_create(UI_W, UI_H);
    lv_display_set_color_format(s_disp, LV_COLOR_FORMAT_RGB565);
    /* buf1 = fb1: the first frame is drawn into the buffer that is not on screen yet. */
    lv_display_set_buffers(s_disp, fb1, fb0, FB_BYTES, LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(s_disp, flush_cb);

    lv_indev_t *in = lv_indev_create();
    lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(in, indev_read_cb);
    lv_indev_set_display(in, s_disp);
    return true;
}

static void screen_wake(void)
{
    if (brd_backlight_set(BACKLIGHT_NORMAL) == ESP_OK) {
        s_dark = false;
    } else {
        ESP_LOGW(TAG, "backlight on failed, retrying");   /* s_dark stays set: the next touch retries */
    }
}

void ui_screen_set_night_window(bool in_night)
{
    s_night = in_night;
    if (!in_night && s_dark) {
        screen_wake();   /* window ended while dark */
        /* s_swallow is left as it is: a waking finger still down stays swallowed until release
         * (poll_touch clears it then), so LVGL never sees that touch as a press. */
        s_last_touch_ms = esp_timer_get_time() / 1000;
    }
}

bool ui_screen_is_dark(void) { return s_dark; }

static void poll_touch(void)
{
    uint16_t x, y;
    int64_t now = esp_timer_get_time() / 1000;
    bool down = brd_touch_get(&x, &y);
    if (down) {
        s_last_touch_ms = now;
    }
    if (s_dark) {
        if (down) {
            screen_wake();   /* the first touch only wakes the screen */
            s_swallow = true;
        }
        s_tpressed = false;
        return;
    }
    if (s_swallow) {
        if (!down) {
            s_swallow = false;
        }
        s_tpressed = false;
        return;
    }
    if (down) {
        s_tx = x;
        s_ty = y;
    } else if (s_night && now - s_last_touch_ms >= NIGHT_IDLE_MS) {
        if (brd_backlight_set(0) == ESP_OK) {
            s_dark = true;
            ESP_LOGI(TAG, "night mode: screen off");
        }
        s_last_touch_ms = now;   /* on failure: retry in 60 s */
    }
    s_tpressed = down;
}

/* ---- The UI task ------------------------------------------------------------------ */
static void ui_task(void *arg)
{
    (void)arg;
    lv_init();
    lv_tick_set_cb(tick_cb);
    lv_log_register_print_cb(lv_log_cb);
    if (!init_display()) {
        vTaskDelete(NULL);
        return;
    }

    ui_lock();
    ui_theme_init();
    if (s_build) {
        s_build();
    }
    ui_unlock();
    s_ready = true;
    s_last_touch_ms = esp_timer_get_time() / 1000;
    ESP_LOGI(TAG, "UI up: LVGL %d.%d.%d, direct mode, 2 framebuffers", LVGL_VERSION_MAJOR, LVGL_VERSION_MINOR,
             LVGL_VERSION_PATCH);

    int64_t t_touch = 0, t_lcd = 0, t_log = 0;
    esp_task_wdt_add(NULL);   /* a stuck UI (deadlock, LVGL assert loop) reboots in 10 s */
    for (;;) {
        esp_task_wdt_reset();
        int64_t now = esp_timer_get_time() / 1000;

        if (now - t_touch >= TOUCH_POLL_MS) {
            t_touch = now;
            poll_touch();
        }

        ui_lock();
        uint32_t wait = lv_timer_handler();
        ui_unlock();

        /* A DMA restart in the next VBlank re-aligns the scan-out with the framebuffer (resets the
         * LCD FIFO and the bounce-buffer state). Invisible when the picture is right; repairs a
         * desync after a late bounce-buffer interrupt (RESTART_IN_VSYNC is off, see sdkconfig.defaults). */
        if (now - t_lcd >= LCD_RESTART_MS) {
            t_lcd = now;
#if !CONFIG_LCD_RGB_RESTART_IN_VSYNC
            esp_lcd_rgb_panel_restart(s_panel);
#endif
        }
        if (t_log == 0 && now >= 4000) {
            t_log = now;
            ESP_LOGI(TAG, "MEM: PSRAM free %u B, internal free %u B (largest block %u B, min ever %u B); UI stack free %u B of %d",
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                     (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                     (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
                     (unsigned)uxTaskGetStackHighWaterMark(NULL), UI_TASK_STACK);
        }

        if (wait > 10) {
            wait = 10;
        } else if (wait < 2) {
            wait = 2;
        }
        vTaskDelay(pdMS_TO_TICKS(wait));
    }
}

bool ui_start(void (*build)(void))
{
    if (s_mtx) {
        return true;
    }
    s_build = build;
    s_mtx = xSemaphoreCreateRecursiveMutex();
    if (!s_mtx || xTaskCreatePinnedToCore(ui_task, "ui", UI_TASK_STACK, NULL, UI_TASK_PRIO, NULL, UI_TASK_CORE) != pdPASS) {
        ESP_LOGE(TAG, "UI task start failed");
        return false;
    }
    return true;
}
