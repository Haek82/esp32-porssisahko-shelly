/**
 * @file sh_parse.c
 * @brief Shelly Cloud Control API v2 parse/build helpers (pure C).
 */
#include "sh.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "cJSON.h"

/* ---- helpers ------------------------------------------------------------ */

static void copy_trunc(char *dst, size_t cap, const char *src)
{
    if (cap == 0) {
        return;
    }
    size_t n = src ? strlen(src) : 0;
    if (n > cap - 1) {
        n = cap - 1;
        /* do not cut a UTF-8 sequence in the middle */
        while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80) {
            n--;
        }
    }
    if (n) {
        memcpy(dst, src, n);
    }
    dst[n] = '\0';
}

static bool ieq(const char *a, const char *b)
{
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return false;
        }
        a++;
        b++;
    }
    return *a == *b;
}

static bool istarts(const char *s, const char *prefix)
{
    while (*prefix) {
        if (!*s || tolower((unsigned char)*s) != tolower((unsigned char)*prefix)) {
            return false;
        }
        s++;
        prefix++;
    }
    return true;
}

static const cJSON *obj_get(const cJSON *o, const char *key)
{
    return cJSON_IsObject(o) ? cJSON_GetObjectItemCaseSensitive(o, key) : NULL;
}

static float num_or_nan(const cJSON *obj, const char *key)
{
    const cJSON *v = obj_get(obj, key);
    return cJSON_IsNumber(v) ? (float)v->valuedouble : NAN;
}

static const char *str_of(const cJSON *obj, const char *key)
{
    const cJSON *v = obj_get(obj, key);
    return (cJSON_IsString(v) && v->valuestring) ? v->valuestring : NULL;
}

/** number, bool or string ("1", "true", "yes", "on") -> bool */
static bool truthy(const cJSON *v)
{
    if (!v) {
        return false;
    }
    if (cJSON_IsBool(v)) {
        return cJSON_IsTrue(v);
    }
    if (cJSON_IsNumber(v)) {
        return v->valuedouble != 0.0;
    }
    if (cJSON_IsString(v) && v->valuestring) {
        const char *s = v->valuestring;
        return strcmp(s, "1") == 0 || ieq(s, "true") || ieq(s, "yes") || ieq(s, "on");
    }
    return false;
}

static void status_init(sh_status_t *s)
{
    memset(s, 0, sizeof(*s));
    s->power_w = s->voltage_v = s->current_a = s->energy_wh = s->temp_c = NAN;
}

/** Fill one channel from a device object. The shape (Gen2+ vs Gen1) is detected from the status keys. */
static void fill_device(const cJSON *dev, uint8_t ch, sh_status_t *out)
{
    const cJSON *status = obj_get(dev, "status");
    const cJSON *settings = obj_get(dev, "settings");

    out->found = true;
    out->online = truthy(obj_get(dev, "online"));

    const char *model = str_of(dev, "code");
    if (!model || !*model) {
        model = str_of(dev, "type");
    }
    copy_trunc(out->model, sizeof(out->model), model);

    /* name: Gen2+ settings.sys.device.name, Gen1 settings.name */
    const char *name = str_of(obj_get(obj_get(settings, "sys"), "device"), "name");
    if (!name || !*name) {
        name = str_of(settings, "name");
    }
    copy_trunc(out->name, sizeof(out->name), name);

    if (!cJSON_IsObject(status)) {
        return;
    }

    char key[16];
    snprintf(key, sizeof(key), "switch:%u", (unsigned)ch);
    const cJSON *sw = obj_get(status, key);
    if (cJSON_IsObject(sw)) {
        out->on = truthy(obj_get(sw, "output"));
        out->power_w = num_or_nan(sw, "apower");
        out->voltage_v = num_or_nan(sw, "voltage");
        out->current_a = num_or_nan(sw, "current");
        out->energy_wh = num_or_nan(obj_get(sw, "aenergy"), "total");
        out->temp_c = num_or_nan(obj_get(sw, "temperature"), "tC");
        return;
    }

    /* Gen1: relays[] + meters[] (meter total in watt-minutes) */
    const cJSON *relays = obj_get(status, "relays");
    if (cJSON_IsArray(relays)) {
        const cJSON *r = cJSON_GetArrayItem(relays, ch);
        if (cJSON_IsObject(r)) {
            out->on = truthy(obj_get(r, "ison"));
        }
        const cJSON *meters = obj_get(status, "meters");
        const cJSON *m = cJSON_IsArray(meters) ? cJSON_GetArrayItem(meters, ch) : NULL;
        if (cJSON_IsObject(m)) {
            out->power_w = num_or_nan(m, "power");
            float total = num_or_nan(m, "total");
            out->energy_wh = isnan(total) ? NAN : total / 60.0f;
        }
        float t = num_or_nan(obj_get(status, "tmp"), "tC");
        if (isnan(t)) {
            t = num_or_nan(status, "temperature");
        }
        out->temp_c = t;
    }
}

/* ---- parse -------------------------------------------------------------- */

ps_err_t sh_parse_get(const char *json, size_t len, const char *const *ids, const uint8_t *channels, int n,
                      sh_status_t *out)
{
    if (!json || !ids || !channels || !out || n < 0) {
        return PS_ERR_ARG;
    }
    for (int i = 0; i < n; i++) {
        status_init(&out[i]);
    }
    cJSON *root = cJSON_ParseWithLength(json, len);
    if (!root) {
        return PS_ERR_PARSE;
    }
    if (!cJSON_IsArray(root)) {
        cJSON_Delete(root);
        return PS_ERR_PARSE;
    }
    for (int i = 0; i < n; i++) {
        if (!ids[i]) {
            continue;
        }
        const cJSON *dev;
        cJSON_ArrayForEach(dev, root)
        {
            const char *id = str_of(dev, "id");
            if (id && strcmp(id, ids[i]) == 0) {
                fill_device(dev, channels[i], &out[i]);
                break;
            }
        }
    }
    cJSON_Delete(root);
    return PS_OK;
}

bool sh_parse_error(const char *json, size_t len, char *buf, size_t buflen)
{
    if (!json || !buf || buflen == 0) {
        return false;
    }
    buf[0] = '\0';
    cJSON *root = cJSON_ParseWithLength(json, len);
    if (!root) {
        return false;
    }
    bool ok = false;
    const cJSON *e = obj_get(root, "error");
    if (cJSON_IsString(e) && e->valuestring && *e->valuestring) {
        const cJSON *msgs = obj_get(obj_get(root, "data"), "messages");
        const cJSON *m0 = cJSON_IsArray(msgs) ? cJSON_GetArrayItem(msgs, 0) : NULL;
        if (cJSON_IsString(m0) && m0->valuestring && *m0->valuestring) {
            snprintf(buf, buflen, "%s: %s", e->valuestring, m0->valuestring);
        } else {
            copy_trunc(buf, buflen, e->valuestring);
        }
        ok = true;
    }
    cJSON_Delete(root);
    return ok;
}

/* ---- builders ----------------------------------------------------------- */

typedef struct {
    char  *buf;
    size_t cap;
    size_t len;
    bool   bad;
} wr_t;

static void wr_ch(wr_t *w, char c)
{
    if (w->len + 1 < w->cap) {
        w->buf[w->len] = c;
    } else {
        w->bad = true;
    }
    w->len++;
}

static void wr_str(wr_t *w, const char *s)
{
    while (*s) {
        wr_ch(w, *s++);
    }
}

static void wr_json_str(wr_t *w, const char *s)
{
    wr_ch(w, '"');
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        switch (c) {
        case '"':
            wr_str(w, "\\\"");
            break;
        case '\\':
            wr_str(w, "\\\\");
            break;
        case '\n':
            wr_str(w, "\\n");
            break;
        case '\r':
            wr_str(w, "\\r");
            break;
        case '\t':
            wr_str(w, "\\t");
            break;
        default:
            if (c < 0x20) {
                char t[8];
                snprintf(t, sizeof(t), "\\u%04x", c);
                wr_str(w, t);
            } else {
                wr_ch(w, (char)c);
            }
        }
    }
    wr_ch(w, '"');
}

static int wr_finish(wr_t *w)
{
    if (w->bad || w->len >= w->cap) {
        w->buf[0] = '\0';
        return -1;
    }
    w->buf[w->len] = '\0';
    return (int)w->len;
}

int sh_build_get_body(char *buf, size_t cap, const char *const *ids, int n)
{
    if (!buf || cap == 0 || !ids || n <= 0) {
        return -1;
    }
    wr_t w = { buf, cap, 0, false };
    wr_str(&w, "{\"ids\":[");
    for (int i = 0; i < n; i++) {
        if (!ids[i]) {
            buf[0] = '\0';
            return -1;
        }
        if (i) {
            wr_ch(&w, ',');
        }
        wr_json_str(&w, ids[i]);
    }
    wr_str(&w, "],\"select\":[\"status\",\"settings\"]}");
    return wr_finish(&w);
}

int sh_build_set_body(char *buf, size_t cap, const char *id, uint8_t channel, bool on)
{
    if (!buf || cap == 0 || !id || !*id) {
        return -1;
    }
    wr_t w = { buf, cap, 0, false };
    wr_str(&w, "{\"id\":");
    wr_json_str(&w, id);
    char t[40];
    snprintf(t, sizeof(t), ",\"channel\":%u,\"on\":%s}", (unsigned)channel, on ? "true" : "false");
    wr_str(&w, t);
    return wr_finish(&w);
}

/* ---- host / id ---------------------------------------------------------- */

bool sh_normalize_host(const char *in, char *out, size_t cap)
{
    if (!in || !out || cap == 0) {
        return false;
    }
    out[0] = '\0';
    while (*in && isspace((unsigned char)*in)) {
        in++;
    }
    if (istarts(in, "https://")) {
        in += 8;
    } else if (istarts(in, "http://")) {
        in += 7;
    }
    /* host ends at the first path / query / fragment delimiter or whitespace */
    size_t n = 0;
    while (in[n] && in[n] != '/' && in[n] != '?' && in[n] != '#' && !isspace((unsigned char)in[n])) {
        n++;
    }
    if (n == 0 || n > SH_HOST_LEN - 1 || n + 1 > cap) {
        return false;
    }
    bool dot = false;
    for (size_t i = 0; i < n; i++) {
        char c = (char)tolower((unsigned char)in[i]);
        if (c == '.') {
            dot = true;
            if (i == 0 || i + 1 == n || in[i - 1] == '.') {
                out[0] = '\0';
                return false;
            }
        } else if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) {
            out[0] = '\0';
            return false;
        }
        out[i] = c;
    }
    if (!dot) {
        out[0] = '\0';
        return false;
    }
    out[n] = '\0';
    return true;
}

bool sh_id_valid(const char *id)
{
    if (!id) {
        return false;
    }
    size_t n = strlen(id);
    if (n < 6 || n > SH_ID_LEN - 1) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)id[i];
        if (c >= 0x80 || !(isalnum(c) || c == '_' || c == '-')) {
            return false;
        }
    }
    return true;
}
