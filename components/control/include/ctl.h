/**
 * @file ctl.h
 * @brief Price-threshold plug control (pure C, T4). Behaviour proven in the Node prototype
 * (shelly_poc/control.js):
 *  - AUTO: decision ON when price <= on_below, OFF when price >= off_above, KEEP in between.
 *  - Edge-triggered: a command is sent only when the decision differs from the last decision
 *    the controller acted on (last_applied). A manual switch therefore holds until the next
 *    threshold crossing ("override").
 *  - MANUAL: the controller never sends anything.
 *  - Changing mode or thresholds resets last_applied, so the current price is applied at once.
 */
#pragma once
#include "ps_types.h"
#include "pr.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { CTL_MODE_AUTO = 0, CTL_MODE_MANUAL = 1 } ctl_mode_t;

typedef struct {
    float on_below;  /**< ON when price <= on_below (c/kWh) */
    float off_above; /**< OFF when price >= off_above; on_below <= off_above */
} ctl_thr_t;

typedef enum { CTL_KEEP = -1, CTL_OFF = 0, CTL_ON = 1 } ctl_decision_t;

typedef struct {
    int8_t last_applied; /**< -1 none, 0 OFF, 1 ON */
    bool   override;     /**< user switched by hand in AUTO; cleared when a decision is applied */
} ctl_state_t;

typedef struct {
    bool send; /**< caller must switch the plug to `on`, then call ctl_command_done on success */
    bool on;
} ctl_cmd_t;

#define CTL_THR_MIN (-50.0f)
#define CTL_THR_MAX (200.0f)

void           ctl_state_init(ctl_state_t *s);
bool           ctl_thr_valid(const ctl_thr_t *t); /**< finite, within MIN..MAX, on_below <= off_above */
ctl_decision_t ctl_decide(float price, const ctl_thr_t *t);

/**
 * One controller tick. No command when mode is MANUAL, have_price or plug_known is false,
 * the decision is KEEP or equals last_applied. If the plug already is in the wanted state,
 * last_applied is updated (and override cleared) without a command.
 */
ctl_cmd_t ctl_evaluate(ctl_mode_t mode, const ctl_thr_t *t, ctl_state_t *s,
                       bool have_price, float price, bool plug_known, bool plug_on);
void ctl_command_done(ctl_state_t *s, bool on);          /**< last_applied = on, override = false */
void ctl_manual_switch(ctl_mode_t mode, ctl_state_t *s); /**< AUTO: override = true */
void ctl_settings_changed(ctl_state_t *s);               /**< reset: re-evaluate at once */

/**
 * Planned state per store slot (out has st->n entries): -1 for slots that ended before `now`
 * and for every slot in MANUAL mode, else 0/1. Simulates the controller from the slot that
 * contains `now`, starting from plug_on and s->last_applied.
 */
void ctl_plan(ctl_mode_t mode, const ctl_thr_t *t, const ctl_state_t *s, bool plug_on,
              const pr_store_t *st, ps_utc_t now, int8_t *out);

typedef struct {
    bool     found;
    ps_utc_t at; /**< start of the first slot whose planned state differs from the current one */
    bool     on;
    float    price;
} ctl_next_t;
ctl_next_t ctl_next_switch(const pr_store_t *st, const int8_t *plan, ps_utc_t now);

typedef struct {
    float on_hours;     /**< planned ON time in [now, now + window_sec) */
    float avg_on_price; /**< mean price of the planned ON slots, NAN if none */
    bool  truncated;    /**< prices end before the window does */
} ctl_summary_t;
ctl_summary_t ctl_summarize(const pr_store_t *st, const int8_t *plan, ps_utc_t now, int window_sec);

#ifdef __cplusplus
}
#endif
