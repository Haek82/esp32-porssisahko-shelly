/**
 * @file pr.h
 * @brief Spot-price store (pure C, T3). Prices are Nord Pool FI day-ahead in c/kWh incl. VAT,
 * 15-minute slots, from https://api.porssisahko.net/v2/latest-prices.json
 *   {"prices":[{"price":21.07,"startDate":"2026-11-26T22:45:00.000Z","endDate":"..."}, ...]}
 * The API returns today+tomorrow starting 00:00 CET (= 01:00 Finnish time), so the store keeps
 * older slots across fetches to cover the first hour of the Finnish day.
 */
#pragma once
#include "ps_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PR_MAX_SLOTS 288 /**< 3 days of 15-minute slots */

typedef struct {
    ps_utc_t start; /**< slot covers [start, start + PS_SLOT_SEC) */
    float    price; /**< c/kWh incl. VAT; may be negative */
} pr_slot_t;

typedef struct {
    pr_slot_t s[PR_MAX_SLOTS]; /**< ascending by start, no duplicates */
    int       n;
} pr_store_t;

void pr_init(pr_store_t *st);

/**
 * Parse the API JSON and merge it into the store: a slot with the same start is replaced, new
 * ones are inserted in order. Afterwards slots that end at or before drop_before are removed.
 * If the store would overflow, the oldest slots are dropped first.
 * On PS_ERR_PARSE the store is unchanged. n_parsed (may be NULL) = slots read from the JSON.
 */
ps_err_t pr_merge_json(pr_store_t *st, const char *json, size_t len, ps_utc_t drop_before, int *n_parsed);

/**
 * Parse the single-slot endpoint reply {"price": number} (https://api.porssisahko.net/v2/price.json?date=...).
 * Anything else (not an object, no/non-numeric/non-finite "price") is PS_ERR_PARSE; *price untouched.
 */
ps_err_t pr_parse_single_json(const char *json, size_t len, float *price);

/**
 * Set one slot: start must be a multiple of PS_SLOT_SEC (else PS_ERR_ARG). Replaces the slot if present,
 * otherwise inserts in order. A full store drops its oldest slot; a slot older than everything in a full
 * store is rejected with PS_ERR_FULL (same policy as pr_merge_json).
 */
ps_err_t pr_set_slot(pr_store_t *st, ps_utc_t start, float price);

int      pr_index_at(const pr_store_t *st, ps_utc_t t);             /**< slot containing t, or -1 */
bool     pr_price_at(const pr_store_t *st, ps_utc_t t, float *out); /**< false if no slot */
ps_utc_t pr_first_start(const pr_store_t *st);                      /**< 0 if empty */
ps_utc_t pr_last_end(const pr_store_t *st);                         /**< 0 if empty */

/** Mean price per hour for [start, start + hours*3600). out[h] = NAN when the hour has no slot. */
void pr_hourly(const pr_store_t *st, ps_utc_t start, int hours, float *out);

/** "2026-11-26T22:45:00.000Z" (fraction and Z optional) -> UTC seconds. */
bool pr_parse_iso_utc(const char *s, ps_utc_t *out);

/**
 * HTTP "Date" header in RFC 7231 IMF-fixdate form, e.g. "Sat, 28 Nov 2026 19:43:12 GMT" -> UTC
 * seconds. Strict: English day and month names (case as in the RFC), two-digit day, " GMT" at the
 * end, the weekday must match the date, year >= 1970. The obsolete RFC 850 / asctime forms are
 * rejected. Used as a clock fallback before SNTP has synced.
 */
bool pr_parse_http_date(const char *s, ps_utc_t *out);

#ifdef __cplusplus
}
#endif
