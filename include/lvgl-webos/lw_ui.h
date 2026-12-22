/* SPDX-License-Identifier: Apache-2.0
 * Widgets shared by webOS LVGL apps. */
#ifndef LW_UI_H
#define LW_UI_H

#include "lw_apps.h"
#include <lvgl.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A container with no background, border, padding or scrolling, that does not
 * take presses. */
lv_obj_t *lw_ui_box(lv_obj_t *parent);

/* A square app icon with a running dot and, if label is true, the title.
 * Add event callbacks to the returned object; lw_ui_app_icon_id() gives the
 * app it stands for. */
lv_obj_t *lw_ui_app_icon(lv_obj_t *parent, const lw_app_info_t *app,
                         int32_t size, bool label);
const char *lw_ui_app_icon_id(const lv_obj_t *icon);

/* Horizontally swiped pages with a row of page indicators under them. */
typedef struct lw_ui_pager lw_ui_pager_t;
lw_ui_pager_t *lw_ui_pager_create(lv_obj_t *parent);
lv_obj_t *lw_ui_pager_obj(lw_ui_pager_t *pager);
void lw_ui_pager_clear(lw_ui_pager_t *pager);
uint32_t lw_ui_pager_page(const lw_ui_pager_t *pager);
void lw_ui_pager_set_page(lw_ui_pager_t *pager, uint32_t page);
lv_obj_t *lw_ui_pager_add_page(lw_ui_pager_t *pager);

/* A small round "+" button, or "-" if remove is true, on the top right corner of
 * an app icon. */
lv_obj_t *lw_ui_app_icon_badge(lv_obj_t *icon, bool remove);

/* A small panel with a title and an arrow pointing at anchor. It closes on a
 * click outside it, on its close button if it has one, or with
 * lw_ui_popup_close(). Only one is open at a time. Returns the column to put the
 * contents in. */
lv_obj_t *lw_ui_popup(lv_obj_t *anchor, const char *title, bool close_button);
void lw_ui_popup_close(void);
/* A labelled switch; cb gets LV_EVENT_VALUE_CHANGED from it. */
lv_obj_t *lw_ui_switch_row(lv_obj_t *parent, const char *text, bool on,
                           lv_event_cb_t cb, void *user);
/* A list entry, highlighted if selected; cb gets LV_EVENT_CLICKED from it. */
lv_obj_t *lw_ui_item(lv_obj_t *parent, const char *text, bool selected,
                     lv_event_cb_t cb, void *user);
/* A row of exclusive choices, and one choice in it; cb gets LV_EVENT_CLICKED. */
lv_obj_t *lw_ui_radio_group(lv_obj_t *parent);
lv_obj_t *lw_ui_radio(lv_obj_t *group, const char *text, bool selected,
                      lv_event_cb_t cb, void *user);

/* A dialog over the dimmed screen, with No and Yes buttons. With on_yes NULL it
 * is a notice without buttons, which closes by itself. */
void lw_ui_confirm(const char *title, const char *message,
                   void (*on_yes)(void *user), void *user);

#ifdef __cplusplus
}
#endif
#endif
