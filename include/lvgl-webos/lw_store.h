/* SPDX-License-Identifier: Apache-2.0
 * The settings an app keeps between runs: one record of named values. On webOS
 * it is the single db8 object of the kind "<app id>:1", which the app owns; this
 * is how com.webos.app.home keeps its settings, and needs the
 * database.operation permission. A desktop build uses a file below the user's
 * configuration directory. */
#ifndef LW_STORE_H
#define LW_STORE_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*lw_store_ready_t)(void *user);

/* Loads the record, creating the kind and the record on the first run. ready is
 * called once the values can be read, also if loading failed. */
void lw_store_open(lw_store_ready_t ready, void *user);

/* Returns the number of values copied to the caller. Free each with free(). */
size_t lw_store_get(const char *key, char **values, size_t max);
/* Returns a copy to free(), or NULL. */
char *lw_store_get_string(const char *key);

bool lw_store_set(const char *key, const char *const *values, size_t count);
bool lw_store_set_string(const char *key, const char *value);

#ifdef __cplusplus
}
#endif
#endif
