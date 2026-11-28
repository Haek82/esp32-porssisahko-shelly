/**
 * Settings model (pure C). One blob per area: header {magic, version, size} + payload.
 * A blob with wrong magic/version/size, unterminated strings or invalid values is ignored
 * (defaults for that part only). Secrets are never logged or printed.
 */
#include "set.h"

#include <math.h>
#include <string.h>

#define SET_MAGIC   0x50534554u /* "PSET" */
#define SET_VERSION 1u

#define KEY_NET   "net"
#define KEY_PLUGS "plugs"
#define KEY_UI    "ui"
#define KEY_DISP  "disp"

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t size; /**< payload bytes after the header */
} blob_hdr_t;

typedef struct {
    uint8_t    count;
    set_plug_t plug[PS_MAX_PLUGS];
} plugs_blob_t;

#define BLOB_MAX (sizeof(blob_hdr_t) + sizeof(set_net_t) + 64)

/* ---- validation (self-contained, no link dependency on control/shelly) ---- */

static bool terminated(const char *s, size_t cap)
{
    return memchr(s, '\0', cap) != NULL;
}

static bool thr_ok(const ctl_thr_t *t)
{
    return isfinite(t->on_below) && isfinite(t->off_above) &&
           t->on_below >= CTL_THR_MIN && t->off_above <= CTL_THR_MAX &&
           t->on_below <= t->off_above;
}

static bool id_ok(const char *id)
{
    size_t n = strnlen(id, SH_ID_LEN);
    if (n < 6 || n >= SH_ID_LEN) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        char c = id[i];
        bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  c == '_' || c == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

static bool mode_ok(ctl_mode_t m)
{
    return (int)m == CTL_MODE_AUTO || (int)m == CTL_MODE_MANUAL;
}

/* ---- public model ---- */

void set_plug_defaults(set_plug_t *p, int index)
{
    memset(p, 0, sizeof *p);
    int n = index + 1;
    if (n < 1 || n > 99) {
        n = 1;
    }
    char *d = p->name;
    const char *pre = "Pistorasia ";
    while (*pre) {
        *d++ = *pre++;
    }
    if (n >= 10) {
        *d++ = (char)('0' + n / 10);
    }
    *d++ = (char)('0' + n % 10);
    *d = '\0';
    p->channel = 0;
    p->mode = CTL_MODE_AUTO;
    p->thr.on_below = 10.0f;
    p->thr.off_above = 20.0f;
}

void set_defaults(set_all_t *s)
{
    memset(s, 0, sizeof *s);
    for (int i = 0; i < PS_MAX_PLUGS; i++) {
        set_plug_defaults(&s->plug[i], i);
    }
    s->disp.night = false;
    s->disp.off_min = 22 * 60;
    s->disp.on_min = 7 * 60;
}

bool set_disp_valid(const set_disp_t *d)
{
    return d && d->off_min <= 1425 && d->on_min <= 1425 && d->off_min % 15 == 0 && d->on_min % 15 == 0;
}

bool set_disp_is_night(const set_disp_t *d, int m)
{
    if (!d || !d->night || m < 0 || m > 1439 || d->off_min == d->on_min) {
        return false;
    }
    if (d->off_min < d->on_min) {
        return m >= d->off_min && m < d->on_min;
    }
    return m >= d->off_min || m < d->on_min; /* wraps past midnight */
}

bool set_net_complete(const set_net_t *n)
{
    return n && n->ssid[0] && n->sh_host[0] && n->sh_key[0];
}

bool set_plug_valid(const set_plug_t *p)
{
    return p && terminated(p->name, sizeof p->name) && terminated(p->id, sizeof p->id) &&
           p->name[0] && id_ok(p->id) && mode_ok(p->mode) && thr_ok(&p->thr);
}

/* ---- blob helpers ---- */

static ps_err_t blob_put(const set_backend_t *b, const char *key, const void *payload, size_t size)
{
    uint8_t buf[BLOB_MAX];
    if (sizeof(blob_hdr_t) + size > sizeof buf) {
        return PS_ERR_FULL;
    }
    blob_hdr_t h = { SET_MAGIC, SET_VERSION, (uint16_t)size };
    memset(buf, 0, sizeof buf);
    memcpy(buf, &h, sizeof h);
    memcpy(buf + sizeof h, payload, size);
    return b->put(b->ctx, key, buf, sizeof h + size);
}

/** PS_OK: payload copied (exactly `size` bytes). NOT_FOUND: missing or malformed. Else backend error. */
static ps_err_t blob_get(const set_backend_t *b, const char *key, void *payload, size_t size)
{
    uint8_t buf[BLOB_MAX];
    size_t len = sizeof buf;
    ps_err_t e = b->get(b->ctx, key, buf, &len);
    if (e == PS_ERR_FULL) {
        return PS_ERR_NOT_FOUND; /* larger than any valid blob */
    }
    if (e != PS_OK) {
        return e;
    }
    blob_hdr_t h;
    if (len != sizeof h + size) {
        return PS_ERR_NOT_FOUND;
    }
    memcpy(&h, buf, sizeof h);
    if (h.magic != SET_MAGIC || h.version != SET_VERSION || h.size != size) {
        return PS_ERR_NOT_FOUND;
    }
    memcpy(payload, buf + sizeof h, size);
    return PS_OK;
}

static bool net_blob_ok(const set_net_t *n)
{
    return terminated(n->ssid, sizeof n->ssid) && terminated(n->pass, sizeof n->pass) &&
           terminated(n->sh_host, sizeof n->sh_host) && terminated(n->sh_key, sizeof n->sh_key);
}

static bool plugs_blob_ok(const plugs_blob_t *p)
{
    if (p->count > PS_MAX_PLUGS) {
        return false;
    }
    for (int i = 0; i < p->count; i++) {
        if (!set_plug_valid(&p->plug[i])) {
            return false;
        }
    }
    return true;
}

static ps_err_t load_plugs(const set_backend_t *b, plugs_blob_t *out)
{
    plugs_blob_t p;
    ps_err_t e = blob_get(b, KEY_PLUGS, &p, sizeof p);
    if (e == PS_OK && !plugs_blob_ok(&p)) {
        e = PS_ERR_NOT_FOUND;
    }
    if (e == PS_OK) {
        *out = p;
    }
    return e;
}

/* ---- load / save ---- */

ps_err_t set_load(const set_backend_t *b, set_all_t *s)
{
    if (!b || !b->get || !s) {
        return PS_ERR_ARG;
    }
    set_defaults(s);
    ps_err_t io = PS_OK;
    ps_err_t e;

    set_net_t n;
    e = blob_get(b, KEY_NET, &n, sizeof n);
    if (e == PS_OK && net_blob_ok(&n)) {
        s->net = n;
    } else if (e != PS_OK && e != PS_ERR_NOT_FOUND) {
        io = e;
    }

    plugs_blob_t p;
    e = load_plugs(b, &p);
    if (e == PS_OK) {
        s->plug_count = p.count;
        for (int i = 0; i < p.count; i++) {
            s->plug[i] = p.plug[i];
        }
    } else if (e != PS_ERR_NOT_FOUND) {
        io = e;
    }

    uint8_t page;
    e = blob_get(b, KEY_UI, &page, sizeof page);
    if (e == PS_OK) {
        s->ui_page = page;
    } else if (e != PS_ERR_NOT_FOUND) {
        io = e;
    }

    /* The struct is stored with a bool: read it as bytes, never trust the stored bool value. */
    set_disp_t d;
    e = blob_get(b, KEY_DISP, &d, sizeof d);
    if (e == PS_OK) {
        uint8_t raw;
        memcpy(&raw, &d.night, 1);
        if (raw <= 1 && set_disp_valid(&d)) {
            s->disp = d;
        }
    } else if (e != PS_ERR_NOT_FOUND) {
        io = e;
    }
    return io;
}

ps_err_t set_save_net(const set_backend_t *b, const set_net_t *n)
{
    if (!b || !b->put || !n) {
        return PS_ERR_ARG;
    }
    set_net_t c = *n;
    c.ssid[sizeof c.ssid - 1] = '\0';
    c.pass[sizeof c.pass - 1] = '\0';
    c.sh_host[sizeof c.sh_host - 1] = '\0';
    c.sh_key[sizeof c.sh_key - 1] = '\0';
    return blob_put(b, KEY_NET, &c, sizeof c);
}

ps_err_t set_save_plugs(const set_backend_t *b, const set_all_t *s)
{
    if (!b || !b->put || !s || s->plug_count > PS_MAX_PLUGS) {
        return PS_ERR_ARG;
    }
    plugs_blob_t p;
    memset(&p, 0, sizeof p);
    p.count = s->plug_count;
    for (int i = 0; i < s->plug_count; i++) {
        if (!set_plug_valid(&s->plug[i])) {
            return PS_ERR_ARG;
        }
        p.plug[i] = s->plug[i];
    }
    return blob_put(b, KEY_PLUGS, &p, sizeof p);
}

ps_err_t set_save_plug_control(const set_backend_t *b, int i, ctl_mode_t mode, const ctl_thr_t *thr)
{
    if (!b || !b->get || !b->put || !thr || !mode_ok(mode) || !thr_ok(thr)) {
        return PS_ERR_ARG;
    }
    plugs_blob_t p;
    ps_err_t e = load_plugs(b, &p);
    if (e == PS_ERR_NOT_FOUND) {
        return PS_ERR_ARG; /* no stored plugs: nothing to update */
    }
    if (e != PS_OK) {
        return e;
    }
    if (i < 0 || i >= p.count) {
        return PS_ERR_ARG;
    }
    p.plug[i].mode = mode;
    p.plug[i].thr = *thr;
    return blob_put(b, KEY_PLUGS, &p, sizeof p);
}

ps_err_t set_save_ui_page(const set_backend_t *b, uint8_t page)
{
    if (!b || !b->put) {
        return PS_ERR_ARG;
    }
    return blob_put(b, KEY_UI, &page, sizeof page);
}

ps_err_t set_save_disp(const set_backend_t *b, const set_disp_t *d)
{
    if (!b || !b->put || !set_disp_valid(d)) {
        return PS_ERR_ARG;
    }
    set_disp_t c;
    memset(&c, 0, sizeof c); /* padding is zero: stable blob bytes */
    c.night = d->night ? true : false;
    c.off_min = d->off_min;
    c.on_min = d->on_min;
    return blob_put(b, KEY_DISP, &c, sizeof c);
}

ps_err_t set_factory_reset(const set_backend_t *b)
{
    if (!b || !b->erase_all) {
        return PS_ERR_ARG;
    }
    return b->erase_all(b->ctx);
}

/* ---- masking ---- */

void set_mask_secret(const char *secret, char *out, size_t cap)
{
    if (!out || cap == 0) {
        return;
    }
    out[0] = '\0';
    if (!secret || !secret[0]) {
        return;
    }
    char tmp[32];
    static const char bullets[] = "\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2";
    memcpy(tmp, bullets, sizeof bullets - 1);
    size_t t = sizeof bullets - 1;
    size_t n = strlen(secret);
    if (n >= 6) {
        const char *tail = secret + n - 4;
        while (*tail && ((unsigned char)*tail & 0xC0) == 0x80) {
            tail++; /* do not start inside a UTF-8 sequence */
        }
        size_t k = strlen(tail);
        memcpy(tmp + t, tail, k);
        t += k;
    }
    if (t > cap - 1) {
        t = cap - 1;
        while (t > 0 && ((unsigned char)tmp[t] & 0xC0) == 0x80) {
            t--; /* cut at a character boundary */
        }
    }
    memcpy(out, tmp, t);
    out[t] = '\0';
}
