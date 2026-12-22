/* SPDX-License-Identifier: Apache-2.0 */
#include "lvgl-webos/lw_app.h"
#include "lvgl-webos/lw_luna.h"
#include "lw_internal.h"

#include <glib.h>
#include <glib-unix.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static lw_app_config_t app_config;
static char app_id[256];
static int32_t screen_w = 1280;
static int32_t screen_h = 720;
static bool quitting;
static bool ready; /* there is a window */

static uint32_t tick(void)
{
    return (uint32_t)(g_get_monotonic_time() / 1000);
}

static gboolean on_signal(gpointer unused)
{
    (void)unused;
    lw_app_quit();
    return G_SOURCE_CONTINUE;
}

/* The application manager reports relaunch and close to registered apps. */
static void on_lifecycle(const char *json, void *unused)
{
    (void)unused;
    if (strstr(json, "\"relaunch\"")) {
        if (!ready)
            return;
        lw_window_show();
        lw_app_raise();
        if (app_config.on_relaunch)
            app_config.on_relaunch(app_config.user);
    } else if (strstr(json, "\"close\"")) {
        lw_app_quit();
    }
}

bool lw_app_init(const lw_app_config_t *config)
{
    app_config = *config;
    const char *id = getenv("APP_ID");
    g_strlcpy(app_id, id && *id ? id : config->id, sizeof(app_id));

    /* SAM starts native apps with a minimal environment. */
    setenv("XDG_RUNTIME_DIR", "/tmp/xdg", 0);

    g_unix_signal_add(SIGTERM, on_signal, NULL);
    g_unix_signal_add(SIGINT, on_signal, NULL);

    if (lw_luna_init(app_id))
        lw_luna_call("luna://com.webos.service.applicationmanager/registerApp",
                     "{\"subscribe\":true}", on_lifecycle, NULL);

    if (!lw_window_open(&screen_w, &screen_h))
        return false;

    lv_init();
    lv_tick_set_cb(tick);
    lv_group_t *group = lv_group_create();
    lv_group_set_default(group);
    lv_display_t *display = lw_window_create(&app_config, app_id, screen_w, screen_h, group);
    if (!display) {
        fprintf(stderr, "lvgl-webos: cannot create the window\n");
        return false;
    }

    lv_theme_t *theme = lv_theme_default_init(display, lv_color_hex(0x35aa64),
                                              lv_color_hex(0x7d848c), true,
                                              lw_font(18));
    lv_display_set_theme(display, theme);

    ready = true;
    return true;
}

static gboolean on_timeout(gpointer expired)
{
    *(bool *)expired = true;
    return G_SOURCE_REMOVE;
}

void lw_app_run(void)
{
    while (!quitting) {
        /* Sleeps until the next LVGL timer, or until something happens. */
        uint32_t wait = lv_timer_handler();
        lw_window_sync();
        if (wait == LV_NO_TIMER_READY) {
            g_main_context_iteration(NULL, TRUE);
        } else if (wait > 0) {
            bool expired = false;
            guint timeout = g_timeout_add(wait, on_timeout, &expired);
            g_main_context_iteration(NULL, TRUE);
            if (!expired)
                g_source_remove(timeout);
        }
        while (!quitting && g_main_context_iteration(NULL, FALSE))
            ;
    }
}

void lw_app_window_closed(void)
{
    lw_app_hide();
}

void lw_app_hide(void)
{
    if (app_config.keep_alive)
        lw_window_hide();
    else
        lw_app_quit();
}

void lw_app_quit(void) { quitting = true; }
bool lw_app_quitting(void) { return quitting; }
const char *lw_app_id(void) { return app_id; }
int32_t lw_app_width(void) { return screen_w; }
int32_t lw_app_height(void) { return screen_h; }

int32_t lw_px(int32_t design_px)
{
    return design_px * screen_h / 720;
}

const lv_font_t *lw_font(int32_t design_px)
{
    static const struct { int32_t px; const lv_font_t *font; } fonts[] = {
        { 14, &lv_font_montserrat_14 }, { 18, &lv_font_montserrat_18 },
        { 24, &lv_font_montserrat_24 }, { 32, &lv_font_montserrat_32 },
        { 48, &lv_font_montserrat_48 },
    };
    int32_t want = lw_px(design_px);
    size_t best = 0;
    for (size_t i = 1; i < sizeof(fonts) / sizeof(fonts[0]); i++)
        if (LV_ABS(fonts[i].px - want) < LV_ABS(fonts[best].px - want))
            best = i;
    return fonts[best].font;
}
