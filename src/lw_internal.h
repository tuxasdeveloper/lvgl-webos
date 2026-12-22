/* SPDX-License-Identifier: Apache-2.0 */
#ifndef LW_INTERNAL_H
#define LW_INTERNAL_H

#include "lvgl-webos/lw_app.h"

/* The window and its input: lw_window_wayland.c on webOS, lw_window_desktop.c
 * elsewhere. */

/* Connects, and waits until the app's display is there. Sets its size if known.
 * False if the app has to quit instead. */
bool lw_window_open(int32_t *w, int32_t *h);
lv_display_t *lw_window_create(const lw_app_config_t *config, const char *app_id,
                               int32_t w, int32_t h, lv_group_t *group);
/* To be called before the main loop sleeps. */
void lw_window_sync(void);
/* Unmaps the window, and maps it again with a new frame. */
void lw_window_hide(void);
void lw_window_show(void);

/* The compositor asked to close the window. */
void lw_app_window_closed(void);

bool lw_app_quitting(void);

#endif
