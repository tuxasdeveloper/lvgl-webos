/* SPDX-License-Identifier: Apache-2.0
 * Desktop build: a fixed app list. Icons are read from LW_MOCK_ICON_DIR/<id>.png */
#include "lw_apps_model.h"

#include <glib.h>
#include <stdio.h>
#include <stdlib.h>

void lw_provider_start(void)
{
    static const char *const list[][2] = {
        { "com.webos.app.videocall", "Video Call" }, { "com.webos.app.enactbrowser", "Web Browser" },
        { "com.palm.app.settings", "Settings" }, { "com.webos.app.camera", "Camera" },
        { "com.webos.app.imageviewer", "Image Viewer" }, { "com.webos.app.videoplayer", "Video Player" },
        { "com.webos.app.mediagallery", "Media Gallery" }, { "com.example.flutter", "Flutter Sample" },
        { "org.example.maps", "Maps" }, { "org.example.music", "Music" }, { "org.example.radio", "Radio" },
        { "org.example.weather", "Weather" }, { "org.example.phone", "Phone" }, { "org.example.notes", "Notes" },
    };
    const char *dir = getenv("LW_MOCK_ICON_DIR");
    for (size_t i = 0; i < sizeof(list) / sizeof(list[0]); i++) {
        g_autofree char *icon = dir ? g_strdup_printf("%s/%s.png", dir, list[i][0]) : NULL;
        if (icon && !g_file_test(icon, G_FILE_TEST_EXISTS))
            g_clear_pointer(&icon, g_free);
        lw_model_put(list[i][0], list[i][1], icon, g_str_has_prefix(list[i][0], "org."));
    }
    const char *running[] = { "com.webos.app.camera", "com.palm.app.settings" };
    lw_model_set_running(running, 2);
    lw_model_changed();
}

void lw_apps_launch(const char *id) { fprintf(stderr, "launch %s\n", id); }

void lw_apps_launch_then(const char *id, void (*launched)(void *user), void *user)
{
    lw_apps_launch(id);
    if (launched)
        launched(user);
}

void lw_apps_remove(const char *id)
{
    fprintf(stderr, "remove %s\n", id);
    lw_model_drop(id);
    lw_model_changed();
}
