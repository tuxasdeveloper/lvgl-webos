/* SPDX-License-Identifier: Apache-2.0 */
#include "lw_apps_model.h"

#include <glib.h>
#include <string.h>

static GPtrArray *apps;      /* lw_app_info_t *, sorted by title */
static GHashTable *running;  /* ids of the running apps */
static lw_apps_changed_cb_t changed_cb;
static void *changed_user;

static void app_free(gpointer data)
{
    lw_app_info_t *app = data;
    g_free(app->id);
    g_free(app->title);
    g_free(app->icon);
    g_free(app);
}

static void ensure(void)
{
    if (!apps) {
        apps = g_ptr_array_new_with_free_func(app_free);
        running = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    }
}

static int by_title(gconstpointer a, gconstpointer b)
{
    const lw_app_info_t *x = *(const lw_app_info_t *const *)a;
    const lw_app_info_t *y = *(const lw_app_info_t *const *)b;
    return g_ascii_strcasecmp(x->title, y->title);
}

void lw_model_clear(void)
{
    ensure();
    g_ptr_array_set_size(apps, 0);
}

void lw_model_drop(const char *id)
{
    ensure();
    for (guint i = 0; i < apps->len; i++) {
        lw_app_info_t *app = g_ptr_array_index(apps, i);
        if (!strcmp(app->id, id)) {
            g_ptr_array_remove_index(apps, i);
            return;
        }
    }
}

void lw_model_put(const char *id, const char *title, const char *icon, bool removable)
{
    lw_model_drop(id);
    lw_app_info_t *app = g_new0(lw_app_info_t, 1);
    app->id = g_strdup(id);
    app->title = g_strdup(title && *title ? title : id);
    app->icon = icon && *icon ? g_strdup(icon) : NULL;
    app->removable = removable;
    app->running = g_hash_table_contains(running, id);
    g_ptr_array_add(apps, app);
}

bool lw_model_set_running(const char *const *ids, size_t count)
{
    ensure();
    bool changed = false;
    g_hash_table_remove_all(running);
    for (size_t i = 0; i < count; i++)
        g_hash_table_add(running, g_strdup(ids[i]));
    for (guint i = 0; i < apps->len; i++) {
        lw_app_info_t *app = g_ptr_array_index(apps, i);
        bool now = g_hash_table_contains(running, app->id);
        changed |= now != app->running;
        app->running = now;
    }
    return changed;
}

void lw_model_changed(void)
{
    g_ptr_array_sort(apps, by_title);
    if (changed_cb)
        changed_cb(changed_user);
}

void lw_apps_watch(lw_apps_changed_cb_t cb, void *user)
{
    ensure();
    changed_cb = cb;
    changed_user = user;
    lw_provider_start();
}

size_t lw_apps_count(void) { return apps ? apps->len : 0; }

const lw_app_info_t *lw_apps_get(size_t index)
{
    return index < lw_apps_count() ? g_ptr_array_index(apps, index) : NULL;
}

const lw_app_info_t *lw_apps_find(const char *id)
{
    for (size_t i = 0; i < lw_apps_count(); i++)
        if (!strcmp(lw_apps_get(i)->id, id))
            return lw_apps_get(i);
    return NULL;
}
