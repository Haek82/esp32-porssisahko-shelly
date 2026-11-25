/**
 * @file ps_port.h
 * @brief The only platform services pure modules may use (mutex, monotonic clock).
 * Target: src/ps_port_idf.c (FreeRTOS, esp_timer). Host: test/host/ps_port_host.c.
 * Logic takes `now` as a parameter; the clock is for platform glue. Owned by T00.
 */
#pragma once
#include "ps_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ps_mutex ps_mutex_t;

ps_mutex_t  *ps_mutex_create(void);
void         ps_mutex_lock(ps_mutex_t *m);
void         ps_mutex_unlock(ps_mutex_t *m);
ps_time_ms_t ps_now_ms(void);

#ifdef __cplusplus
}
#endif
