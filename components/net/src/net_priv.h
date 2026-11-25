/* Internal to the net component. */
#pragma once
#include "esp_err.h"

/** Start the captive DNS task (UDP 53): every A query is answered with 192.168.4.1, other queries are ignored.
 *  Safe to call again (no-op while running). */
esp_err_t net_dns_start(void);
