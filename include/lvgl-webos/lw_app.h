/* SPDX-License-Identifier: Apache-2.0
 * Application window, scaling and lifecycle of an LVGL app on webOS. */
#ifndef LW_APP_H
#define LW_APP_H

#include <stdbool.h>
#include <lvgl.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *id;          /* used when SAM did not set APP_ID */
    const char *title;
    const char *window_type; /* NULL: _WEBOS_WINDOW_TYPE_CARD */
    /* Like a keepAlive web app: when the compositor closes the window, as it
     * does to the home screen when another app comes up, the window is hidden
     * and the app keeps running. It shows again when the app is relaunched.
     * SIGTERM, which the application manager sends to close the app, still
     * quits. */
    bool keep_alive;
    void (*on_relaunch)(void *user);
    void *user;
} lw_app_config_t;

/* Initialises LVGL, creates a full-screen window with pointer and keyboard
 * input, gives it its webOS identity and registers with the application
 * manager. */
bool lw_app_init(const lw_app_config_t *config);
/* Runs LVGL and the GLib default main context until lw_app_quit(). */
void lw_app_run(void);
void lw_app_quit(void);
/* What window.close() does in a web app: with keep_alive the window is
 * hidden until the app is relaunched, otherwise the app quits. */
void lw_app_hide(void);
/* Brings the window to the front, or sends it behind the other apps. */
void lw_app_raise(void);
void lw_app_minimize(void);

const char *lw_app_id(void);
int32_t lw_app_width(void);
int32_t lw_app_height(void);

/* Sizes are designed for a screen 720 pixels high; these scale them. */
int32_t lw_px(int32_t design_px);
const lv_font_t *lw_font(int32_t design_px);

#ifdef __cplusplus
}
#endif
#endif
