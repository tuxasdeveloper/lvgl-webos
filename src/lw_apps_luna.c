/* SPDX-License-Identifier: Apache-2.0
 * Launch points and running apps from the application manager (SAM). */
#include "lw_apps_model.h"
#include "lvgl-webos/lw_luna.h"

#include <glib.h>
#include <pbnjson.h>
#include <stdio.h>
#include <stdlib.h>

#define SAM "luna://com.webos.service.applicationmanager/"

static jvalue_ref parse(const char *json)
{
    JSchemaInfo schema;
    jschema_info_init(&schema, jschema_all(), NULL, NULL);
    return jdom_parse(j_cstr_to_buffer(json), DOMOPT_NOOPT, &schema);
}

static jvalue_ref member(jvalue_ref object, const char *key)
{
    jvalue_ref value = NULL;
    if (!jis_object(object) || !jobject_get_exists(object, j_cstr_to_buffer(key), &value))
        return NULL;
    return value;
}

/* Returns a copy to g_free(), or NULL. */
static char *text(jvalue_ref object, const char *key)
{
    jvalue_ref value = member(object, key);
    if (!value || !jis_string(value))
        return NULL;
    raw_buffer buffer = jstring_get_fast(value);
    return g_strndup(buffer.m_str, buffer.m_len);
}

static void put_launch_point(jvalue_ref point)
{
    g_autofree char *id = text(point, "id");
    if (!id)
        return;
    g_autofree char *title = text(point, "title");
    g_autofree char *icon = text(point, "icon");
    bool removable = false;
    jvalue_ref value = member(point, "removable");
    if (value && jis_boolean(value))
        jboolean_get(value, &removable);
    lw_model_put(id, title, icon, removable);
}

static void on_launch_points(const char *json, void *user)
{
    (void)user;
    jvalue_ref root = parse(json);
    jvalue_ref list = member(root, "launchPoints");
    jvalue_ref one = member(root, "launchPoint");
    g_autofree char *change = text(root, "change");

    if (list && jis_array(list)) {
        lw_model_clear();
        for (ssize_t i = 0; i < jarray_size(list); i++)
            put_launch_point(jarray_get(list, i));
    } else if (change) {
        /* Changes arrive as one launch point, nested or at the top level. */
        jvalue_ref point = one ? one : root;
        if (!g_strcmp0(change, "removed")) {
            g_autofree char *id = text(point, "id");
            if (id)
                lw_model_drop(id);
        } else {
            put_launch_point(point);
        }
    } else {
        j_release(&root);
        return;
    }
    j_release(&root);
    lw_model_changed();
}

static void on_running(const char *json, void *user);

/* SAM drops "running" updates while an app is starting, so ask again whenever
 * an app changes state. */
static void on_life_status(const char *json, void *user)
{
    (void)json; (void)user;
    lw_luna_call(SAM "running", "{}", on_running, NULL);
}

/* Each display has its own apps. */
static bool on_this_display(jvalue_ref app)
{
    const char *mine = getenv("DISPLAY_ID");
    jvalue_ref value = member(app, "displayId");
    int32_t display = 0;
    if (value && jis_number(value))
        jnumber_get_i32(value, &display);
    return display == (mine ? atoi(mine) : 0);
}

static void on_running(const char *json, void *user)
{
    (void)user;
    jvalue_ref root = parse(json);
    jvalue_ref list = member(root, "running");
    if (list && jis_array(list)) {
        GPtrArray *ids = g_ptr_array_new_with_free_func(g_free);
        for (ssize_t i = 0; i < jarray_size(list); i++) {
            jvalue_ref app = jarray_get(list, i);
            char *id = on_this_display(app) ? text(app, "id") : NULL;
            if (id)
                g_ptr_array_add(ids, id);
        }
        bool changed = lw_model_set_running((const char *const *)ids->pdata, ids->len);
        g_ptr_array_free(ids, TRUE);
        if (changed)
            lw_model_changed();
    }
    j_release(&root);
}

void lw_provider_start(void)
{
    lw_luna_call(SAM "listLaunchPoints", "{\"subscribe\":true}", on_launch_points, NULL);
    lw_luna_call(SAM "running", "{\"subscribe\":true}", on_running, NULL);
    lw_luna_call(SAM "getAppLifeStatus", "{\"subscribe\":true}", on_life_status, NULL);
}

static bool call_with_id(const char *uri, const char *id, const char *extra,
                         lw_luna_cb_t cb, void *user)
{
    g_autofree char *escaped = g_strescape(id, NULL);
    g_autofree char *payload = g_strdup_printf("{\"id\":\"%s\"%s}", escaped, extra);
    return lw_luna_call(uri, payload, cb, user);
}

typedef struct {
    void (*launched)(void *user);
    void *user;
} launch_t;

static void on_launch_reply(const char *json, void *data)
{
    launch_t *launch = data;
    jvalue_ref reply = parse(json);
    jvalue_ref ok = member(reply, "returnValue");
    bool success = false;
    if (ok && jis_boolean(ok))
        jboolean_get(ok, &success);
    j_release(&reply);
    if (success)
        launch->launched(launch->user);
    g_free(launch);
}

void lw_apps_launch_then(const char *id, void (*launched)(void *user), void *user)
{
    const char *display = getenv("DISPLAY_ID");
    char extra[64];
    snprintf(extra, sizeof(extra), ",\"params\":{\"displayAffinity\":%d}",
             display ? atoi(display) : 0);
    launch_t *launch = NULL;
    if (launched) {
        launch = g_new(launch_t, 1);
        *launch = (launch_t){ launched, user };
    }
    if (!call_with_id(SAM "launch", id, extra, launch ? on_launch_reply : NULL, launch))
        g_free(launch);
}

void lw_apps_launch(const char *id)
{
    lw_apps_launch_then(id, NULL, NULL);
}

void lw_apps_remove(const char *id)
{
    call_with_id("luna://com.webos.appInstallService/remove", id, ",\"subscribe\":false",
                 NULL, NULL);
}
