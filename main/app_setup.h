/**
 * @file app_setup.h
 * @brief Setup web server (T10): esp_http_server on port 80 serving the embedded setup page and
 * the JSON API. Endpoints and security rules: main/web/README.md.
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Start the server. Needs settings (set_nvs_init done) and net_init done.
 * ap_mode = true: SoftAP setup mode, no PIN, captive-portal redirects (unknown paths -> 302 to
 * http://192.168.4.1/). ap_mode = false: station mode, every /api call needs the X-Pin header;
 * call app_setup_set_pin() first (before or after start; without a valid PIN all /api calls give 403).
 * Calling it again while running returns ESP_OK (mode is not changed).
 */
esp_err_t app_setup_start(bool ap_mode);

/**
 * Stop the server (no-op when not running) and forget the PIN. A pending restart after a save stays armed.
 * Never blocks: the PIN is cleared at once (all /api calls 403), httpd_stop() runs in a short-lived
 * helper task. A following app_setup_start() waits up to 2 s for that stop, then returns
 * ESP_ERR_INVALID_STATE.
 */
void app_setup_stop(void);

/**
 * Set the PIN the setup page must send (STA mode). T9 generates it and shows it on the screen.
 * @param pin          digits/characters, 1..7 chars; NULL or "" closes the page (all /api calls 403)
 * @param valid_until_ms  absolute time on the monotonic clock (esp_timer_get_time()/1000, ps_time_ms_t)
 * Setting a PIN resets the wrong-attempt counter (5 wrong PINs lock the page until a new PIN is set).
 */
void app_setup_set_pin(const char *pin, int64_t valid_until_ms);

/** True after PIN_MAX_WRONG wrong PINs, until a new PIN is set or the server is stopped. */
bool app_setup_locked(void);

#ifdef __cplusplus
}
#endif
