/**
 * @file set_nvs.h
 * @brief NVS backend for the settings (TARGET ONLY, namespace "panel").
 * Public header uses only ps/set types, so it pulls no ESP-IDF headers into callers
 * except esp_err.h for set_nvs_init's return type.
 */
#pragma once
#include "esp_err.h"
#include "set.h"

#ifdef __cplusplus
extern "C" {
#endif

/** nvs_flash_init(); on NO_FREE_PAGES / NEW_VERSION_FOUND erase the partition and init again.
 *  Then opens namespace "panel". Call once at boot before set_load. */
esp_err_t set_nvs_init(void);

/** Backend (one NVS blob per key, nvs_commit after every put). Valid after set_nvs_init. */
const set_backend_t *set_nvs_backend(void);

#ifdef __cplusplus
}
#endif
