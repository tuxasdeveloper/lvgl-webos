/* SPDX-License-Identifier: Apache-2.0
 * The app's settings in db8, kept the way com.webos.app.home keeps them: one
 * object of the kind "<app id>:1", read with find and changed with merge. */
#include "lvgl-webos/lw_store.h"
#include "lvgl-webos/lw_app.h"
#include "lvgl-webos/lw_luna.h"

#include <glib.h>
#include <pbnjson.h>
#include <stdlib.h>
#include <string.h>

#define DB "luna://com.webos.service.db/"

static jvalue_ref record; /* a copy of the stored object */
static lw_store_ready_t ready_cb;
static void *ready_user;

static jvalue_ref string(const char *text)
{
    return jstring_create_copy(j_cstr_to_buffer(text));
}

static jvalue_ref member(jvalue_ref object, const char *key)
{
    jvalue_ref value = NULL;
    if (!object || !jis_object(object) ||
        !jobject_get_exists(object, j_cstr_to_buffer(key), &value))
        return NULL;
    return value;
}

static void set_member(jvalue_ref object, const char *key, jvalue_ref value)
{
    jobject_put(object, string(key), value);
}

static jvalue_ref kind_name(void)
{
    g_autofree char *kind = g_strdup_printf("%s:1", lw_app_id());
    return string(kind);
}

/* Sends the payload under the app id, which owns the kind, and releases it. */
static bool call(const char *method, jvalue_ref payload, lw_luna_cb_t cb)
{
    g_autofree char *uri = g_strconcat(DB, method, NULL);
    bool sent = lw_luna_call_as_app(uri, jvalue_stringify(payload), cb, NULL);
    j_release(&payload);
    return sent;
}

static jvalue_ref query(void)
{
    jvalue_ref from = jobject_create();
    set_member(from, "from", kind_name());
    return from;
}

static void done(void)
{
    if (!ready_cb)
        return;
    lw_store_ready_t ready = ready_cb;
    ready_cb = NULL;
    ready(ready_user);
}

static bool on_first_display(void)
{
    const char *display = getenv("DISPLAY_ID");
    return !display || atoi(display) == 0;
}

static void on_found(const char *json, void *user)
{
    (void)user;
    JSchemaInfo schema;
    jschema_info_init(&schema, jschema_all(), NULL, NULL);
    jvalue_ref reply = jdom_parse(j_cstr_to_buffer(json), DOMOPT_NOOPT, &schema);
    jvalue_ref results = member(reply, "results");

    if (results && jis_array(results) && jarray_size(results) > 0) {
        j_release(&record);
        record = jvalue_duplicate(jarray_get(results, 0));
    } else if (results && on_first_display()) {
        /* The first run: create the object that merge will change. One
         * instance does that, as in com.webos.app.home. */
        jvalue_ref object = jobject_create();
        set_member(object, "_kind", kind_name());
        jvalue_ref objects = jarray_create(NULL);
        jarray_append(objects, object);
        jvalue_ref payload = jobject_create();
        set_member(payload, "objects", objects);
        call("put", payload, NULL);
    }
    j_release(&reply);
    done();
}

static void find(void)
{
    jvalue_ref payload = jobject_create();
    set_member(payload, "query", query());
    if (!call("find", payload, on_found))
        done();
}

static void on_kind(const char *json, void *user)
{
    (void)json; (void)user;
    find();
}

void lw_store_open(lw_store_ready_t ready, void *user)
{
    ready_cb = ready;
    ready_user = user;
    if (!record)
        record = jobject_create();

    jvalue_ref payload = jobject_create();
    set_member(payload, "id", kind_name());
    set_member(payload, "owner", string(lw_app_id()));
    set_member(payload, "indexes", jarray_create(NULL));
    if (!call("putKind", payload, on_kind))
        done();
}

static char *copy(jvalue_ref value)
{
    if (!value || !jis_string(value))
        return NULL;
    raw_buffer buffer = jstring_get_fast(value);
    return strndup(buffer.m_str, buffer.m_len);
}

size_t lw_store_get(const char *key, char **values, size_t max)
{
    jvalue_ref list = member(record, key);
    size_t count = 0;
    if (!list || !jis_array(list))
        return 0;
    for (ssize_t i = 0; i < jarray_size(list) && count < max; i++) {
        char *value = copy(jarray_get(list, i));
        if (value)
            values[count++] = value;
    }
    return count;
}

char *lw_store_get_string(const char *key)
{
    return copy(member(record, key));
}

/* Takes over value. */
static bool merge(const char *key, jvalue_ref value)
{
    if (!record)
        record = jobject_create();
    set_member(record, key, jvalue_duplicate(value));

    jvalue_ref props = jobject_create();
    set_member(props, key, value);
    jvalue_ref payload = jobject_create();
    set_member(payload, "query", query());
    set_member(payload, "props", props);
    return call("merge", payload, NULL);
}

bool lw_store_set(const char *key, const char *const *values, size_t count)
{
    jvalue_ref list = jarray_create(NULL);
    for (size_t i = 0; i < count; i++)
        jarray_append(list, string(values[i]));
    return merge(key, list);
}

bool lw_store_set_string(const char *key, const char *value)
{
    return merge(key, string(value));
}
