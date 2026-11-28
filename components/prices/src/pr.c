/**
 * @file pr.c
 * @brief Spot-price store (pure C). See pr.h.
 */
#include "pr.h"

#include <math.h>
#include <string.h>

#include "cJSON.h"

/* ---- date helpers (no timegm/mktime) ------------------------------------ */

static bool is_leap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }

static int days_in_month(int y, int m)
{
    static const int d[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return (m == 2 && is_leap(y)) ? 29 : d[m - 1];
}

/** Days since 1970-01-01 for a proleptic Gregorian date (Howard Hinnant's algorithm). */
static int64_t days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const int     yoe = (int)(y - era * 400);
    const int     doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const int     doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

static bool read_digits(const char **p, int n, int *out)
{
    int v = 0;
    for (int i = 0; i < n; i++) {
        char c = (*p)[i];
        if (c < '0' || c > '9') return false;
        v = v * 10 + (c - '0');
    }
    *p += n;
    *out = v;
    return true;
}

bool pr_parse_iso_utc(const char *s, ps_utc_t *out)
{
    if (!s || !out) return false;
    const char *p = s;
    int Y, M, D, h, mi, se;
    if (!read_digits(&p, 4, &Y)) return false;
    if (*p++ != '-') return false;
    if (!read_digits(&p, 2, &M)) return false;
    if (*p++ != '-') return false;
    if (!read_digits(&p, 2, &D)) return false;
    if (*p != 'T' && *p != ' ') return false;
    p++;
    if (!read_digits(&p, 2, &h)) return false;
    if (*p++ != ':') return false;
    if (!read_digits(&p, 2, &mi)) return false;
    if (*p++ != ':') return false;
    if (!read_digits(&p, 2, &se)) return false;
    if (*p == '.') { /* fraction: ignored, at least one digit */
        p++;
        if (*p < '0' || *p > '9') return false;
        while (*p >= '0' && *p <= '9') p++;
    }
    if (*p == 'Z') p++;
    if (*p != '\0') return false;
    if (Y < 1970 || M < 1 || M > 12 || D < 1 || D > days_in_month(Y, M)) return false;
    if (h > 23 || mi > 59 || se > 59) return false;
    *out = days_from_civil(Y, M, D) * 86400 + h * 3600 + mi * 60 + se;
    return true;
}

static bool read_name(const char **p, const char *const *names, int count, int *idx)
{
    for (int i = 0; i < count; i++) {
        if (strncmp(*p, names[i], 3) == 0) {
            *p += 3;
            *idx = i;
            return true;
        }
    }
    return false;
}

bool pr_parse_http_date(const char *s, ps_utc_t *out)
{
    static const char *const wd[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char *const mon[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    if (!s || !out) return false;
    const char *p = s;
    int w, D, M, Y, h, mi, se;
    if (!read_name(&p, wd, 7, &w)) return false;
    if (*p++ != ',' || *p++ != ' ') return false;
    if (!read_digits(&p, 2, &D)) return false;
    if (*p++ != ' ') return false;
    if (!read_name(&p, mon, 12, &M)) return false;
    M++;
    if (*p++ != ' ') return false;
    if (!read_digits(&p, 4, &Y)) return false;
    if (*p++ != ' ') return false;
    if (!read_digits(&p, 2, &h)) return false;
    if (*p++ != ':') return false;
    if (!read_digits(&p, 2, &mi)) return false;
    if (*p++ != ':') return false;
    if (!read_digits(&p, 2, &se)) return false;
    if (strcmp(p, " GMT") != 0) return false;
    if (Y < 1970 || D < 1 || D > days_in_month(Y, M)) return false;
    if (h > 23 || mi > 59 || se > 59) return false;
    int64_t days = days_from_civil(Y, M, D);
    if ((int)((days + 4) % 7) != w) return false;   /* 1970-01-01 was a Thursday */
    *out = days * 86400 + h * 3600 + mi * 60 + se;
    return true;
}

/* ---- store -------------------------------------------------------------- */

void pr_init(pr_store_t *st)
{
    if (st) memset(st, 0, sizeof(*st));
}

/** First index with s[i].start >= t (n if none). */
static int lower_bound(const pr_store_t *st, ps_utc_t t)
{
    int lo = 0, hi = st->n;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (st->s[mid].start < t) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

/** Insert or replace one slot, dropping the oldest on overflow. */
static void put_slot(pr_store_t *st, ps_utc_t start, float price)
{
    int i = lower_bound(st, start);
    if (i < st->n && st->s[i].start == start) {
        st->s[i].price = price;
        return;
    }
    if (st->n >= PR_MAX_SLOTS) {
        if (i == 0) return; /* older than everything we hold: it would be the one dropped */
        memmove(&st->s[0], &st->s[1], (size_t)(PR_MAX_SLOTS - 1) * sizeof(pr_slot_t));
        st->n--;
        i--;
    }
    memmove(&st->s[i + 1], &st->s[i], (size_t)(st->n - i) * sizeof(pr_slot_t));
    st->s[i].start = start;
    st->s[i].price = price;
    st->n++;
}

ps_err_t pr_merge_json(pr_store_t *st, const char *json, size_t len, ps_utc_t drop_before, int *n_parsed)
{
    if (n_parsed) *n_parsed = 0;
    if (!st || !json) return PS_ERR_ARG;

    cJSON *root = cJSON_ParseWithLength(json, len);
    if (!root) return PS_ERR_PARSE;
    const cJSON *arr = cJSON_IsObject(root) ? cJSON_GetObjectItemCaseSensitive(root, "prices") : NULL;
    if (!cJSON_IsArray(arr)) {
        cJSON_Delete(root);
        return PS_ERR_PARSE;
    }

    pr_store_t tmp = *st; /* commit only when everything went well */
    int        count = 0;
    const cJSON *it;
    cJSON_ArrayForEach(it, arr)
    {
        if (!cJSON_IsObject(it)) continue;
        const cJSON *jp = cJSON_GetObjectItemCaseSensitive(it, "price");
        const cJSON *js = cJSON_GetObjectItemCaseSensitive(it, "startDate");
        const cJSON *je = cJSON_GetObjectItemCaseSensitive(it, "endDate");
        if (!cJSON_IsNumber(jp) || !isfinite(jp->valuedouble)) continue;
        if (!cJSON_IsString(js) || !js->valuestring) continue;
        ps_utc_t start;
        if (!pr_parse_iso_utc(js->valuestring, &start)) continue;

        /* endDate spanning 60 min (or 30/45) -> that many 15-min slots with the same price */
        int      nslots = 1;
        ps_utc_t end;
        if (cJSON_IsString(je) && je->valuestring && pr_parse_iso_utc(je->valuestring, &end) && end > start) {
            int64_t k = ((end - start) + PS_SLOT_SEC / 2) / PS_SLOT_SEC; /* 14:59.999 -> 1, 59:59.999 -> 4 */
            if (k > 4) k = 4;
            if (k > 1) nslots = (int)k;
        }
        for (int k = 0; k < nslots; k++) {
            put_slot(&tmp, start + (ps_utc_t)k * PS_SLOT_SEC, (float)jp->valuedouble);
            count++;
        }
    }
    cJSON_Delete(root);

    if (drop_before > 0) {
        int keep = 0;
        while (keep < tmp.n && tmp.s[keep].start + PS_SLOT_SEC <= drop_before) keep++;
        if (keep > 0) {
            memmove(&tmp.s[0], &tmp.s[keep], (size_t)(tmp.n - keep) * sizeof(pr_slot_t));
            tmp.n -= keep;
        }
    }
    *st = tmp;
    if (n_parsed) *n_parsed = count;
    return PS_OK;
}

ps_err_t pr_parse_single_json(const char *json, size_t len, float *price)
{
    if (!json || !price) return PS_ERR_ARG;
    cJSON *root = cJSON_ParseWithLength(json, len);
    if (!root) return PS_ERR_PARSE;
    const cJSON *jp = cJSON_IsObject(root) ? cJSON_GetObjectItemCaseSensitive(root, "price") : NULL;
    if (!cJSON_IsNumber(jp) || !isfinite(jp->valuedouble)) {
        cJSON_Delete(root);
        return PS_ERR_PARSE;
    }
    *price = (float)jp->valuedouble;
    cJSON_Delete(root);
    return PS_OK;
}

ps_err_t pr_set_slot(pr_store_t *st, ps_utc_t start, float price)
{
    if (!st || start < 0 || start % PS_SLOT_SEC != 0 || !isfinite(price)) return PS_ERR_ARG;
    int i = lower_bound(st, start);
    bool present = i < st->n && st->s[i].start == start;
    if (!present && st->n >= PR_MAX_SLOTS && i == 0) return PS_ERR_FULL;
    put_slot(st, start, price);
    return PS_OK;
}

int pr_index_at(const pr_store_t *st, ps_utc_t t)
{
    if (!st || st->n <= 0) return -1;
    int i = lower_bound(st, t + 1) - 1; /* last slot with start <= t */
    if (i < 0) return -1;
    return (t < st->s[i].start + PS_SLOT_SEC) ? i : -1;
}

bool pr_price_at(const pr_store_t *st, ps_utc_t t, float *out)
{
    int i = pr_index_at(st, t);
    if (i < 0) return false;
    if (out) *out = st->s[i].price;
    return true;
}

ps_utc_t pr_first_start(const pr_store_t *st)
{
    return (st && st->n > 0) ? st->s[0].start : 0;
}

ps_utc_t pr_last_end(const pr_store_t *st)
{
    return (st && st->n > 0) ? st->s[st->n - 1].start + PS_SLOT_SEC : 0;
}

void pr_hourly(const pr_store_t *st, ps_utc_t start, int hours, float *out)
{
    if (!out) return;
    for (int h = 0; h < hours; h++) {
        ps_utc_t a = start + (ps_utc_t)h * 3600, b = a + 3600;
        double   sum = 0;
        int      n = 0;
        if (st) {
            for (int i = lower_bound(st, a); i < st->n && st->s[i].start < b; i++) {
                sum += st->s[i].price;
                n++;
            }
        }
        out[h] = n ? (float)(sum / n) : NAN;
    }
}
