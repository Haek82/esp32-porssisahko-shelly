/**
 * @file ps_json.h
 * @brief Cheap JSON pre-checks before cJSON parsing (pure C, host-tested).
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * True when the bracket/brace nesting depth of s[0..len) is at most max_depth.
 * Brackets inside strings are ignored (backslash escapes handled). Does not validate the JSON:
 * cJSON does that. Used to reject deeply nested input before cJSON recurses on a small stack.
 * NULL s with len 0 is depth 0.
 */
bool ps_json_nesting_ok(const char *s, size_t len, int max_depth);

#ifdef __cplusplus
}
#endif
