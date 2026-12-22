/* SPDX-License-Identifier: Apache-2.0 */
#include "lvgl-webos/lw_luna.h"

#include <glib.h>
#include <luna-service2/lunaservice.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    lw_luna_cb_t cb;
    void *user;
    bool once;
} call_t;

static LSHandle *handle;
static char *app_name;

/* Calls under the app id itself. Every instance of the app needs that name now
 * and then, and one process at a time can hold it: it is registered when there
 * is something to send, and released once the replies are in. */
typedef struct {
    char *uri;
    char *payload;
    lw_luna_cb_t cb;
    void *user;
} app_call_t;

static LSHandle *app_handle;
static GQueue waiting = G_QUEUE_INIT;
static unsigned in_flight;
static unsigned attempts;
static guint retry_timer;
static guint release_timer;

static void log_error(const char *what, LSError *error)
{
    fprintf(stderr, "lvgl-webos: %s: %s\n", what, error->message);
    LSErrorFree(error);
}

static LSHandle *bus_register(const char *name)
{
    LSHandle *bus = NULL;
    LSError error;
    LSErrorInit(&error);
    if (!LSRegister(name, &bus, &error)) {
        log_error(name, &error);
        return NULL;
    }
    if (!LSGmainContextAttach(bus, g_main_context_default(), &error)) {
        log_error("LSGmainContextAttach", &error);
        return NULL;
    }
    return bus;
}

bool lw_luna_init(const char *app_id)
{
    if (handle)
        return true;

    /* SAM gives each native app instance the bus name to register. */
    char fallback[280];
    const char *name = getenv("LS2_NAME");
    if (!name || !*name) {
        snprintf(fallback, sizeof(fallback), "%s-%d", app_id, (int)getpid());
        name = fallback;
    }

    app_name = g_strdup(app_id);
    handle = bus_register(name);
    return handle != NULL;
}

static bool on_reply(LSHandle *sh, LSMessage *message, void *context)
{
    (void)sh;
    call_t *call = context;
    const char *payload = LSMessageGetPayload(message);
    if (payload && strstr(payload, "\"returnValue\":false"))
        fprintf(stderr, "lvgl-webos: luna call failed: %s\n", payload);
    if (payload)
        call->cb(payload, call->user);
    if (call->once)
        g_free(call);
    return true;
}

static bool send(LSHandle *bus, const char *uri, const char *payload,
                 lw_luna_cb_t cb, void *user)
{
    if (!bus)
        return false;

    /* The context of a one-shot call goes with its reply; that of a
     * subscription lives as long as the app. */
    call_t *call = NULL;
    if (cb) {
        call = g_new(call_t, 1);
        call->cb = cb;
        call->user = user;
        call->once = !strstr(payload, "\"subscribe\":true");
    }

    LSError error;
    LSErrorInit(&error);
    LSFilterFunc filter = cb ? on_reply : NULL;
    bool sent = call && !call->once
        ? LSCall(bus, uri, payload, filter, call, NULL, &error)
        : LSCallOneReply(bus, uri, payload, filter, call, NULL, &error);
    if (!sent) {
        log_error(uri, &error);
        g_free(call);
        return false;
    }
    return true;
}

bool lw_luna_call(const char *uri, const char *payload, lw_luna_cb_t cb, void *user)
{
    return send(handle, uri, payload, cb, user);
}

static void app_call_free(app_call_t *call)
{
    g_free(call->uri);
    g_free(call->payload);
    g_free(call);
}

static gboolean release_name(gpointer unused)
{
    (void)unused;
    release_timer = 0;
    LSError error;
    LSErrorInit(&error);
    if (!LSUnregister(app_handle, &error))
        log_error("LSUnregister", &error);
    app_handle = NULL;
    return G_SOURCE_REMOVE;
}

static void release_when_idle(void)
{
    if (app_handle && !in_flight && g_queue_is_empty(&waiting) && !release_timer)
        release_timer = g_timeout_add(100, release_name, NULL);
}

static void app_call_done(app_call_t *call, const char *json)
{
    if (call->cb)
        call->cb(json, call->user);
    app_call_free(call);
}

static void on_app_reply(const char *json, void *context)
{
    /* The callback may send the next call, so it runs while this one still
     * counts as in flight. */
    app_call_done(context, json);
    in_flight--;
    release_when_idle();
}

static void send_waiting(void);

static gboolean retry(gpointer unused)
{
    (void)unused;
    retry_timer = 0;
    send_waiting();
    return G_SOURCE_REMOVE;
}

static void send_waiting(void)
{
    static const char failed[] = "{\"returnValue\":false}";
    app_call_t *call;

    if (release_timer) {
        g_source_remove(release_timer);
        release_timer = 0;
    }
    if (!app_handle) {
        LSError error;
        LSErrorInit(&error);
        LSHandle *bus = NULL;
        if (LSRegister(app_name, &bus, &error) &&
            LSGmainContextAttach(bus, g_main_context_default(), &error)) {
            app_handle = bus;
        } else if (++attempts < 100) { /* another instance has the name */
            LSErrorFree(&error);
            if (!retry_timer)
                retry_timer = g_timeout_add(100, retry, NULL);
            return;
        } else {
            log_error(app_name, &error);
            attempts = 0;
            while ((call = g_queue_pop_head(&waiting)))
                app_call_done(call, failed);
            return;
        }
    }
    attempts = 0;
    while ((call = g_queue_pop_head(&waiting))) {
        in_flight++;
        if (!send(app_handle, call->uri, call->payload, on_app_reply, call)) {
            in_flight--;
            app_call_done(call, failed);
        }
    }
    release_when_idle();
}

bool lw_luna_call_as_app(const char *uri, const char *payload, lw_luna_cb_t cb, void *user)
{
    if (!app_name)
        return false;
    app_call_t *call = g_new(app_call_t, 1);
    call->uri = g_strdup(uri);
    call->payload = g_strdup(payload);
    call->cb = cb;
    call->user = user;
    g_queue_push_tail(&waiting, call);
    send_waiting();
    return true;
}
