/**
 * @file set_ram.h
 * @brief RAM key/value backend for host tests (pure C). Fixed table, no malloc.
 */
#pragma once
#include "set.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SET_RAM_KEYS     8
#define SET_RAM_KEY_LEN  16
#define SET_RAM_VAL_MAX  1024

typedef struct {
    char    key[SET_RAM_KEY_LEN];
    uint8_t data[SET_RAM_VAL_MAX];
    size_t  len;
    bool    used;
} set_ram_entry_t;

typedef struct {
    set_ram_entry_t e[SET_RAM_KEYS];
    int  puts;       /**< number of put calls (also failed ones) */
    bool fail_put;   /**< test hook: put returns PS_ERR_IO */
    bool fail_get;   /**< test hook: get returns PS_ERR_IO */
} set_ram_t;

/** Clear the table and fill `be` (be->ctx = ram). */
void set_ram_init(set_ram_t *ram, set_backend_t *be);

#ifdef __cplusplus
}
#endif
