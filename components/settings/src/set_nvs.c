/* TARGET ONLY (ESP-IDF). Not built on the host. Values are never logged. */
#include "set_nvs.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include "nvs_flash.h"

#define NS "panel"

static const char *TAG = "set_nvs";
static nvs_handle_t s_h;
static bool s_open;
static SemaphoreHandle_t s_mtx;   /* recursive: callers may hold it around several gets/puts */

void set_nvs_lock(void)
{
    if (s_mtx) {
        xSemaphoreTakeRecursive(s_mtx, portMAX_DELAY);
    }
}

void set_nvs_unlock(void)
{
    if (s_mtx) {
        xSemaphoreGiveRecursive(s_mtx);
    }
}

static ps_err_t map(esp_err_t e)
{
    switch (e) {
    case ESP_OK:                      return PS_OK;
    case ESP_ERR_NVS_NOT_FOUND:       return PS_ERR_NOT_FOUND;
    case ESP_ERR_NVS_INVALID_LENGTH:  return PS_ERR_FULL;
    default:                          return PS_ERR_IO;
    }
}

static ps_err_t be_get(void *ctx, const char *key, void *buf, size_t *len)
{
    (void)ctx;
    if (!s_open || !key || !buf || !len) {
        return PS_ERR_STATE;
    }
    size_t n = *len;
    set_nvs_lock();
    esp_err_t e = nvs_get_blob(s_h, key, buf, &n);
    set_nvs_unlock();
    if (e == ESP_OK) {
        *len = n;
    }
    return map(e);
}

static ps_err_t be_put(void *ctx, const char *key, const void *buf, size_t len)
{
    (void)ctx;
    if (!s_open || !key || (!buf && len)) {
        return PS_ERR_STATE;
    }
    set_nvs_lock();
    esp_err_t e = nvs_set_blob(s_h, key, buf, len);
    if (e == ESP_OK) {
        e = nvs_commit(s_h); /* atomic: power loss keeps old or new */
    }
    set_nvs_unlock();
    return map(e);
}

static ps_err_t be_erase_all(void *ctx)
{
    (void)ctx;
    if (!s_open) {
        return PS_ERR_STATE;
    }
    set_nvs_lock();
    esp_err_t e = nvs_erase_all(s_h);
    if (e == ESP_OK) {
        e = nvs_commit(s_h);
    }
    set_nvs_unlock();
    return map(e);
}

static const set_backend_t s_be = { be_get, be_put, be_erase_all, NULL };

esp_err_t set_nvs_init(void)
{
    if (!s_mtx) {
        s_mtx = xSemaphoreCreateRecursiveMutex();
    }
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS erased and re-initialised (%s)", esp_err_to_name(e));
        e = nvs_flash_erase();
        if (e == ESP_OK) {
            e = nvs_flash_init();
        }
    }
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "nvs_flash_init failed: %s", esp_err_to_name(e));
        return e;
    }
    if (!s_open) {
        e = nvs_open(NS, NVS_READWRITE, &s_h);
        if (e != ESP_OK) {
            ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(e));
            return e;
        }
        s_open = true;
    }
    return ESP_OK;
}

const set_backend_t *set_nvs_backend(void)
{
    return &s_be;
}
