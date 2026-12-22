/* SPDX-License-Identifier: Apache-2.0
 * Luna service bus calls. Replies arrive in the GLib default main context. */
#ifndef LW_LUNA_H
#define LW_LUNA_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*lw_luna_cb_t)(const char *json, void *user);

/* Connects to the bus. lw_app_init() does this. */
bool lw_luna_init(const char *app_id);
/* cb may be NULL. A call whose payload has "subscribe":true stays open. */
bool lw_luna_call(const char *uri, const char *payload, lw_luna_cb_t cb, void *user);

/* The same, sent under the bus name <app id> instead of the instance's name,
 * for what only the app id may do, such as owning a db8 kind. One process at a
 * time can hold that name, so it is only held until the replies are in; while
 * another instance has it, the call waits. Not for subscriptions. */
bool lw_luna_call_as_app(const char *uri, const char *payload, lw_luna_cb_t cb, void *user);

#ifdef __cplusplus
}
#endif
#endif
