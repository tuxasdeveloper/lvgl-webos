/* SPDX-License-Identifier: Apache-2.0
 * Desktop build: there is no Luna bus. */
#include "lvgl-webos/lw_luna.h"
#include <stdio.h>

bool lw_luna_init(const char *app_id) { (void)app_id; return false; }

bool lw_luna_call(const char *uri, const char *payload, lw_luna_cb_t cb, void *user)
{
    (void)cb; (void)user;
    fprintf(stderr, "lvgl-webos (desktop): %s %s\n", uri, payload);
    return false;
}

bool lw_luna_call_as_app(const char *uri, const char *payload, lw_luna_cb_t cb, void *user)
{
    return lw_luna_call(uri, payload, cb, user);
}
