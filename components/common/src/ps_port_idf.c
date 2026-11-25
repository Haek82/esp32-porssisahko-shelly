#include "ps_port.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

struct ps_mutex { SemaphoreHandle_t h; };

ps_mutex_t *ps_mutex_create(void)
{
    ps_mutex_t *m = pvPortMalloc(sizeof(*m));
    if (!m) return NULL;
    m->h = xSemaphoreCreateMutex();
    if (!m->h) { vPortFree(m); return NULL; }
    return m;
}
void ps_mutex_lock(ps_mutex_t *m)   { xSemaphoreTake(m->h, portMAX_DELAY); }
void ps_mutex_unlock(ps_mutex_t *m) { xSemaphoreGive(m->h); }
ps_time_ms_t ps_now_ms(void)        { return esp_timer_get_time() / 1000; }
