/* SPDX-License-Identifier: Apache-2.0
 * The app list behind lw_apps.h, filled by a Luna or a desktop provider. */
#ifndef LW_APPS_MODEL_H
#define LW_APPS_MODEL_H

#include "lvgl-webos/lw_apps.h"

void lw_model_clear(void);
/* Adds the app, or replaces the one with the same id. */
void lw_model_put(const char *id, const char *title, const char *icon, bool removable);
void lw_model_drop(const char *id);
/* Returns whether an app in the list started or stopped. */
bool lw_model_set_running(const char *const *ids, size_t count);
void lw_model_changed(void);

void lw_provider_start(void);

#endif
