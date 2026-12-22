/* SPDX-License-Identifier: Apache-2.0 */
#include "lvgl-webos/lw_store.h"
#include "lvgl-webos/lw_app.h"

#include <glib.h>
#include <stdio.h>
#include <string.h>

#define GROUP "store"

static char *store_path(void)
{
    return g_build_filename(g_get_user_config_dir(), lw_app_id(), "settings.ini", NULL);
}

static GKeyFile *load(const char *path)
{
    GKeyFile *file = g_key_file_new();
    g_key_file_load_from_file(file, path, G_KEY_FILE_NONE, NULL);
    return file;
}

size_t lw_store_get(const char *key, char **values, size_t max)
{
    g_autofree char *path = store_path();
    GKeyFile *file = load(path);
    gsize length = 0;
    char **list = g_key_file_get_string_list(file, GROUP, key, &length, NULL);
    size_t count = 0;
    for (; list && count < length && count < max; count++)
        values[count] = strdup(list[count]);
    g_strfreev(list);
    g_key_file_free(file);
    return count;
}

bool lw_store_set(const char *key, const char *const *values, size_t count)
{
    g_autofree char *path = store_path();
    g_autofree char *directory = g_path_get_dirname(path);
    g_mkdir_with_parents(directory, 0700);

    GKeyFile *file = load(path);
    g_key_file_set_string_list(file, GROUP, key, values, count);
    GError *error = NULL;
    bool saved = g_key_file_save_to_file(file, path, &error);
    if (!saved) {
        fprintf(stderr, "lvgl-webos: cannot save %s: %s\n", path, error->message);
        g_error_free(error);
    }
    g_key_file_free(file);
    return saved;
}

void lw_store_open(lw_store_ready_t ready, void *user)
{
    ready(user);
}

char *lw_store_get_string(const char *key)
{
    char *value = NULL;
    lw_store_get(key, &value, 1);
    return value;
}

bool lw_store_set_string(const char *key, const char *value)
{
    return lw_store_set(key, &value, 1);
}
