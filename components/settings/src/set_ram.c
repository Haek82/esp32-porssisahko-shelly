#include "set_ram.h"
#include <string.h>

static set_ram_entry_t *find(set_ram_t *r, const char *key, bool create)
{
    if (!key || strlen(key) >= SET_RAM_KEY_LEN) {
        return NULL;
    }
    for (int i = 0; i < SET_RAM_KEYS; i++) {
        if (r->e[i].used && strcmp(r->e[i].key, key) == 0) {
            return &r->e[i];
        }
    }
    if (create) {
        for (int i = 0; i < SET_RAM_KEYS; i++) {
            if (!r->e[i].used) {
                strcpy(r->e[i].key, key);
                return &r->e[i];
            }
        }
    }
    return NULL;
}

static ps_err_t ram_get(void *ctx, const char *key, void *buf, size_t *len)
{
    set_ram_t *r = ctx;
    if (!r || !key || !buf || !len) {
        return PS_ERR_ARG;
    }
    if (r->fail_get) {
        return PS_ERR_IO;
    }
    set_ram_entry_t *e = find(r, key, false);
    if (!e || e->len == 0) {
        return PS_ERR_NOT_FOUND;
    }
    if (*len < e->len) {
        return PS_ERR_FULL;
    }
    memcpy(buf, e->data, e->len);
    *len = e->len;
    return PS_OK;
}

static ps_err_t ram_put(void *ctx, const char *key, const void *buf, size_t len)
{
    set_ram_t *r = ctx;
    if (!r || !key || (!buf && len)) {
        return PS_ERR_ARG;
    }
    r->puts++;
    if (r->fail_put) {
        return PS_ERR_IO;
    }
    if (len > SET_RAM_VAL_MAX) {
        return PS_ERR_FULL;
    }
    set_ram_entry_t *e = find(r, key, true);
    if (!e) {
        return PS_ERR_FULL;
    }
    if (len) {
        memcpy(e->data, buf, len);
    }
    e->len = len;
    e->used = true;
    return PS_OK;
}

static ps_err_t ram_erase_all(void *ctx)
{
    set_ram_t *r = ctx;
    if (!r) {
        return PS_ERR_ARG;
    }
    if (r->fail_put) {
        return PS_ERR_IO;
    }
    memset(r->e, 0, sizeof r->e);
    return PS_OK;
}

void set_ram_init(set_ram_t *ram, set_backend_t *be)
{
    memset(ram, 0, sizeof *ram);
    be->get = ram_get;
    be->put = ram_put;
    be->erase_all = ram_erase_all;
    be->ctx = ram;
}
