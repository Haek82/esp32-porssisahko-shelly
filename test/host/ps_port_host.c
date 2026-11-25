/* Host implementation of ps_port.h: no-op locks, settable fake clock. */
#include "ps_port_host.h"
#include <stdlib.h>

struct ps_mutex { int dummy; };
static ps_time_ms_t s_now;

ps_mutex_t *ps_mutex_create(void) { return calloc(1, sizeof(ps_mutex_t)); }
void ps_mutex_lock(ps_mutex_t *m)   { (void)m; }
void ps_mutex_unlock(ps_mutex_t *m) { (void)m; }
ps_time_ms_t ps_now_ms(void) { return s_now; }
void ps_port_host_set_now(ps_time_ms_t ms) { s_now = ms; }
