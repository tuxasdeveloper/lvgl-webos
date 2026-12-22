/* SPDX-License-Identifier: Apache-2.0
 * The window of the desktop build: LVGL's SDL driver. */
#include "lw_internal.h"

#include <stdio.h>
#include <stdlib.h>

bool lw_window_open(int32_t *w, int32_t *h)
{
    /* LW_SIZE=WIDTHxHEIGHT sets the window size. */
    const char *size = getenv("LW_SIZE");
    int width, height;
    if (size && sscanf(size, "%dx%d", &width, &height) == 2 && width > 0 && height > 0) {
        *w = width;
        *h = height;
    }
    return true;
}

lv_display_t *lw_window_create(const lw_app_config_t *config, const char *app_id,
                               int32_t w, int32_t h, lv_group_t *group)
{
    (void)app_id;
    lv_display_t *display = lv_sdl_window_create(w, h);
    if (!display)
        return NULL;
    lv_sdl_window_set_title(display, config->title);
    lv_sdl_mouse_create();
    lv_sdl_mousewheel_create();
    lv_indev_set_group(lv_sdl_keyboard_create(), group);
    return display;
}

void lw_window_sync(void) {}
void lw_window_hide(void) {}
void lw_window_show(void) {}
void lw_app_raise(void) {}
void lw_app_minimize(void) {}
