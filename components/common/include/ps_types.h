/**
 * @file ps_types.h
 * @brief Shared types for the pörssisähkö + Shelly panel. Owned by the orchestrator (T00).
 * Pure C: usable on host and target.
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int64_t ps_time_ms_t; /**< monotonic ms since boot */
typedef int64_t ps_utc_t;     /**< UTC seconds since 1970-01-01 */

typedef enum {
    PS_OK = 0,
    PS_ERR_ARG,       /**< bad argument */
    PS_ERR_PARSE,     /**< malformed input (JSON, date, ...) */
    PS_ERR_FULL,      /**< fixed-size table full */
    PS_ERR_NOT_FOUND, /**< key / item missing */
    PS_ERR_STATE,     /**< not allowed in the current state */
    PS_ERR_IO,        /**< backend (NVS, ...) failed */
} ps_err_t;

#define PS_MAX_PLUGS 4    /**< plugs the panel can control */
#define PS_SLOT_SEC  900  /**< price slot length: 15 min */

#ifdef __cplusplus
}
#endif
