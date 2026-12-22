/* SPDX-License-Identifier: Apache-2.0
 * The launch points known to the application manager. */
#ifndef LW_APPS_H
#define LW_APPS_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char *id;
    char *title;
    char *icon;       /* absolute path, or NULL */
    bool removable;
    bool running;
} lw_app_info_t;

typedef void (*lw_apps_changed_cb_t)(void *user);

/* Follows the launch points and the running apps; cb runs on every change. */
void lw_apps_watch(lw_apps_changed_cb_t cb, void *user);
/* The list is sorted by title and is valid until the next change. */
size_t lw_apps_count(void);
const lw_app_info_t *lw_apps_get(size_t index);
const lw_app_info_t *lw_apps_find(const char *id);

void lw_apps_launch(const char *id);
/* Calls launched once the application manager has launched the app, or
 * brought it back if it was running. */
void lw_apps_launch_then(const char *id, void (*launched)(void *user), void *user);
void lw_apps_remove(const char *id);

#ifdef __cplusplus
}
#endif
#endif
