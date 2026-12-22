/* SPDX-License-Identifier: Apache-2.0 */
#include "lvgl-webos/lw_ui.h"
#include "lvgl-webos/lw_app.h"

#include <glib.h>
#include <string.h>
#include <unistd.h>

/* The colours of the webOS OSE UI guide. */
#define PANEL  0x575e66
#define ROW    0x7d848c
#define TEXT   0xe6e6e6
#define GREEN  0x35aa64
#define KNOB   0xaeaeae

lv_obj_t *lw_ui_box(lv_obj_t *parent)
{
    lv_obj_t *box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    /* Presses pass through a box unless the caller makes it clickable. */
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    return box;
}

static void free_on_delete(lv_event_t *e)
{
    g_free(lv_event_get_user_data(e));
}

/* The colour of the placeholder icon follows from the app id. */
static lv_color_t color_of(const char *id)
{
    static const uint32_t colors[] = { 0x3f6fb5, 0x2f8f83, 0x8a5bb0, 0xb0663a, 0x4d7c3a, 0xa84a5e };
    return lv_color_hex(colors[g_str_hash(id) % (sizeof(colors) / sizeof(colors[0]))]);
}

/* LVGL reads files through the drive letter of its POSIX driver. Only PNG
 * files that exist and decode are used. */
static char *icon_source(const char *path)
{
    if (!path || !g_str_has_suffix(path, ".png") || access(path, R_OK) != 0)
        return NULL;
    char *source = g_strdup_printf("%c:%s", LV_FS_POSIX_LETTER, path);
    lv_image_header_t header;
    if (lv_image_decoder_get_info(source, &header) != LV_RESULT_OK)
        g_clear_pointer(&source, g_free);
    return source;
}

lv_obj_t *lw_ui_app_icon(lv_obj_t *parent, const lw_app_info_t *app,
                         int32_t size, bool label)
{
    /* Without a label there is still room beside the picture for the badge. */
    int32_t width = size + lw_px(label ? 56 : 16);
    /* Headroom over the picture for the badge, which overlaps its corner. */
    int32_t top = lw_px(8);
    int32_t height = top + size + lw_px(label ? 60 : 16);

    lv_obj_t *item = lw_ui_box(parent);
    lv_obj_set_size(item, width, height);
    lv_obj_add_flag(item, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(item, LV_OBJ_FLAG_SCROLL_CHAIN);
    lv_obj_set_style_translate_y(item, -lw_px(4), LV_STATE_PRESSED);
    lv_obj_set_style_opa(item, LV_OPA_70, LV_STATE_PRESSED);
    char *id = g_strdup(app->id);
    lv_obj_set_user_data(item, id);
    lv_obj_add_event_cb(item, free_on_delete, LV_EVENT_DELETE, id);

    char *source = icon_source(app->icon);
    if (source) {
        /* A scaled image ignores its own corner radius, so a box clips it. */
        lv_obj_t *frame = lw_ui_box(item);
        lv_obj_set_size(frame, size, size);
        lv_obj_align(frame, LV_ALIGN_TOP_MID, 0, top);
        lv_obj_set_style_radius(frame, size / 6, 0);
        lv_obj_set_style_clip_corner(frame, true, 0);
        lv_obj_t *image = lv_image_create(frame);
        lv_obj_set_size(image, size, size);
        lv_image_set_inner_align(image, LV_IMAGE_ALIGN_CONTAIN);
        lv_image_set_src(image, source);
        lv_obj_add_event_cb(image, free_on_delete, LV_EVENT_DELETE, source);
    } else {
        lv_obj_t *tile = lw_ui_box(item);
        lv_obj_remove_flag(tile, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(tile, size, size);
        lv_obj_align(tile, LV_ALIGN_TOP_MID, 0, top);
        lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(tile, color_of(app->id), 0);
        lv_obj_set_style_radius(tile, size / 6, 0);
        lv_obj_t *initial = lv_label_create(tile);
        char first[8] = { 0 };
        g_utf8_strncpy(first, app->title, 1);
        lv_label_set_text(initial, first);
        lv_obj_set_style_text_font(initial, lw_font(size > lw_px(80) ? 48 : 32), 0);
        lv_obj_set_style_text_color(initial, lv_color_white(), 0);
        lv_obj_center(initial);
    }

    if (app->running) {
        lv_obj_t *dot = lw_ui_box(item);
        lv_obj_set_size(dot, lw_px(8), lw_px(8));
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, lv_color_hex(0xd9d9d9), 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        lv_obj_align(dot, LV_ALIGN_TOP_MID, 0, top + size + lw_px(5));
    }

    if (label) {
        lv_obj_t *title = lv_label_create(item);
        lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_size(title, width, LV_SIZE_CONTENT);
        /* Up to two lines, then dots. */
        lv_obj_set_style_max_height(title, 2 * lv_font_get_line_height(lw_font(18)), 0);
        lv_label_set_text(title, app->title);
        lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(title, lw_font(18), 0);
        lv_obj_set_style_text_color(title, lv_color_hex(TEXT), 0);
        lv_obj_align(title, LV_ALIGN_TOP_MID, 0, top + size + lw_px(14));
    }
    return item;
}

const char *lw_ui_app_icon_id(const lv_obj_t *icon)
{
    return lv_obj_get_user_data((lv_obj_t *)icon);
}

struct lw_ui_pager {
    lv_obj_t *root;
    lv_obj_t *tiles;
    lv_obj_t *dots;
    uint32_t pages;
    uint32_t current; /* lv_tileview keeps pointing at a deleted tile */
};

static void pager_mark(lw_ui_pager_t *pager, uint32_t current)
{
    pager->current = current;
    for (uint32_t i = 0; i < lv_obj_get_child_count(pager->dots); i++)
        lv_obj_set_style_bg_opa(lv_obj_get_child(pager->dots, i),
                                i == current ? LV_OPA_COVER : LV_OPA_30, 0);
}

static void on_page_changed(lv_event_t *e)
{
    lw_ui_pager_t *pager = lv_event_get_user_data(e);
    lv_obj_t *tile = lv_tileview_get_tile_active(pager->tiles);
    if (tile)
        pager_mark(pager, lv_obj_get_index(tile));
}

static void on_dot(lv_event_t *e)
{
    lw_ui_pager_t *pager = lv_event_get_user_data(e);
    uint32_t page = lv_obj_get_index(lv_event_get_current_target_obj(e));
    lv_tileview_set_tile_by_index(pager->tiles, page, 0, LV_ANIM_ON);
    pager_mark(pager, page);
}

lw_ui_pager_t *lw_ui_pager_create(lv_obj_t *parent)
{
    lw_ui_pager_t *pager = g_new0(lw_ui_pager_t, 1);
    pager->root = lw_ui_box(parent);
    lv_obj_set_flex_flow(pager->root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(pager->root, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_add_event_cb(pager->root, free_on_delete, LV_EVENT_DELETE, pager);

    pager->tiles = lv_tileview_create(pager->root);
    lv_obj_set_width(pager->tiles, lv_pct(100));
    lv_obj_set_flex_grow(pager->tiles, 1);
    lv_obj_set_style_bg_opa(pager->tiles, LV_OPA_TRANSP, 0);
    lv_obj_set_scrollbar_mode(pager->tiles, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_event_cb(pager->tiles, on_page_changed, LV_EVENT_VALUE_CHANGED, pager);

    pager->dots = lw_ui_box(pager->root);
    lv_obj_set_size(pager->dots, lv_pct(100), lw_px(36));
    lv_obj_set_flex_flow(pager->dots, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(pager->dots, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(pager->dots, lw_px(8), 0);
    return pager;
}

lv_obj_t *lw_ui_pager_obj(lw_ui_pager_t *pager) { return pager->root; }

void lw_ui_pager_clear(lw_ui_pager_t *pager)
{
    lv_obj_clean(pager->tiles);
    lv_obj_clean(pager->dots);
    lv_obj_scroll_to(pager->tiles, 0, 0, LV_ANIM_OFF);
    pager->pages = 0;
    pager->current = 0;
}

uint32_t lw_ui_pager_page(const lw_ui_pager_t *pager) { return pager->current; }

void lw_ui_pager_set_page(lw_ui_pager_t *pager, uint32_t page)
{
    if (!pager->pages)
        return;
    if (page >= pager->pages)
        page = pager->pages - 1;
    lv_obj_update_layout(pager->tiles);
    lv_tileview_set_tile_by_index(pager->tiles, page, 0, LV_ANIM_OFF);
    pager_mark(pager, page);
}

lv_obj_t *lw_ui_pager_add_page(lw_ui_pager_t *pager)
{
    lv_obj_t *page = lv_tileview_add_tile(pager->tiles, pager->pages, 0, LV_DIR_HOR);

    lv_obj_t *dot = lw_ui_box(pager->dots);
    lv_obj_set_size(dot, lw_px(48), lw_px(8));
    lv_obj_set_ext_click_area(dot, lw_px(10));
    lv_obj_add_flag(dot, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(dot, lv_color_white(), 0);
    lv_obj_add_event_cb(dot, on_dot, LV_EVENT_CLICKED, pager);
    pager->pages++;
    pager_mark(pager, pager->current);
    return page;
}

static void badge_bar(lv_obj_t *badge, int32_t width, int32_t height)
{
    lv_obj_t *stroke = lw_ui_box(badge);
    lv_obj_set_size(stroke, width, height);
    lv_obj_set_style_bg_color(stroke, lv_color_hex(TEXT), 0);
    lv_obj_set_style_bg_opa(stroke, LV_OPA_COVER, 0);
    lv_obj_center(stroke);
}

lv_obj_t *lw_ui_app_icon_badge(lv_obj_t *icon, bool remove)
{
    /* Sizes and place as measured in the UI guide. */
    int32_t size = lw_px(21);
    int32_t length = lw_px(13), thickness = LV_MAX(lw_px(2), 1);
    lv_obj_add_flag(icon, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    /* The picture is the first child of the icon, and fills its width. */
    lv_obj_t *picture = lv_obj_get_child(icon, 0);
    lv_obj_update_layout(icon);

    lv_obj_t *badge = lw_ui_box(icon);
    lv_obj_set_size(badge, size, size);
    lv_obj_set_style_radius(badge, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(badge, lv_color_hex(0xa0a0a0), 0);
    lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
    lv_obj_set_ext_click_area(badge, lw_px(12));
    lv_obj_add_flag(badge, LV_OBJ_FLAG_CLICKABLE);
    /* Over the corner of the picture. */
    lv_obj_align_to(badge, picture, LV_ALIGN_TOP_RIGHT, lw_px(7), -lw_px(7));

    badge_bar(badge, length, thickness);
    if (!remove)
        badge_bar(badge, thickness, length);
    return badge;
}

static lv_obj_t *popup;

static void on_popup_deleted(lv_event_t *e)
{
    if (lv_event_get_target_obj(e) == popup)
        popup = NULL;
}

void lw_ui_popup_close(void)
{
    if (!popup)
        return;
    /* Deferred, so that this may be called from an event of the popup. */
    lv_obj_add_flag(popup, LV_OBJ_FLAG_HIDDEN);
    lv_obj_delete_async(popup);
    popup = NULL;
}

static void on_popup_dismiss(lv_event_t *e)
{
    (void)e;
    lw_ui_popup_close();
}

static void popup_place(void *unused);

static void draw_arrow(lv_event_t *e)
{
    lv_obj_t *arrow = lv_event_get_current_target_obj(e);
    bool down = lv_obj_has_flag(arrow, LV_OBJ_FLAG_USER_1);
    lv_area_t a;
    lv_obj_get_coords(arrow, &a);

    lv_draw_triangle_dsc_t triangle;
    lv_draw_triangle_dsc_init(&triangle);
    triangle.color = lv_color_hex(PANEL);
    triangle.opa = LV_OPA_COVER;
    triangle.p[0].x = a.x1;
    triangle.p[0].y = down ? a.y1 : a.y2;
    triangle.p[1].x = a.x2;
    triangle.p[1].y = down ? a.y1 : a.y2;
    triangle.p[2].x = (a.x1 + a.x2) / 2;
    triangle.p[2].y = down ? a.y2 : a.y1;
    lv_draw_triangle(lv_event_get_layer(e), &triangle);
}

lv_obj_t *lw_ui_popup(lv_obj_t *anchor, const char *title, bool close_button)
{
    lw_ui_popup_close();

    /* A clear sheet over everything catches the clicks outside the panel. */
    popup = lw_ui_box(lv_layer_top());
    lv_obj_set_size(popup, lw_app_width(), lw_app_height());
    lv_obj_add_flag(popup, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(popup, on_popup_dismiss, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(popup, on_popup_deleted, LV_EVENT_DELETE, NULL);

    lv_obj_t *panel = lw_ui_box(popup);
    lv_obj_set_size(panel, lw_px(close_button ? 330 : 272), LV_SIZE_CONTENT);
    lv_obj_add_flag(panel, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(panel, lv_color_hex(PANEL), 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(panel, lw_px(8), 0);
    lv_obj_set_style_pad_all(panel, lw_px(24), 0);
    lv_obj_set_style_pad_row(panel, lw_px(14), 0);
    lv_obj_set_style_text_color(panel, lv_color_hex(TEXT), 0);
    lv_obj_set_style_text_font(panel, lw_font(18), 0);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);

    lv_obj_t *header = lv_label_create(panel);
    lv_label_set_long_mode(header, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(header, lv_pct(90), lv_font_get_line_height(lw_font(18)));
    lv_obj_set_style_pad_left(header, lw_px(12), 0);
    lv_label_set_text(header, title);

    if (close_button) {
        lv_obj_t *close = lv_label_create(panel);
        lv_label_set_text(close, LV_SYMBOL_CLOSE);
        lv_obj_add_flag(close, LV_OBJ_FLAG_IGNORE_LAYOUT | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_ext_click_area(close, lw_px(12));
        lv_obj_align(close, LV_ALIGN_TOP_RIGHT, lw_px(10), -lw_px(8));
        lv_obj_add_event_cb(close, on_popup_dismiss, LV_EVENT_CLICKED, NULL);
    }

    /* The line stops short of the edge in a popup without a close button. */
    lv_obj_t *line = lw_ui_box(panel);
    lv_obj_set_size(line, lv_pct(close_button ? 100 : 82), 2);
    lv_obj_set_style_bg_color(line, lv_color_hex(ROW), 0);
    lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);

    lv_obj_t *content = lw_ui_box(panel);
    lv_obj_set_size(content, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(content, lw_px(16), 0);

    /* Above the anchor if the panel fits there, else below it. The caller adds
     * the contents afterwards, so place it once the layout is known. */
    lv_obj_set_user_data(panel, anchor);
    lv_async_call(popup_place, NULL);
    return content;
}

static void popup_place(void *unused)
{
    (void)unused;
    /* The popup may have closed, or been replaced and placed, since. */
    lv_obj_t *panel = popup ? lv_obj_get_child(popup, 0) : NULL;
    lv_obj_t *anchor = panel ? lv_obj_get_user_data(panel) : NULL;
    if (!anchor || !lv_obj_is_valid(anchor))
        return;
    lv_obj_set_user_data(panel, NULL);
    lv_obj_update_layout(panel);

    lv_area_t a;
    lv_obj_get_coords(anchor, &a);
    int32_t width = lv_obj_get_width(panel);
    int32_t height = lv_obj_get_height(panel);
    int32_t margin = lw_px(12);
    int32_t arrow_w = lw_px(20), arrow_h = lw_px(10);
    int32_t middle = (a.x1 + a.x2) / 2;
    int32_t y = a.y1 - height - arrow_h - margin / 2;
    bool above = y >= margin;
    if (!above)
        y = a.y2 + arrow_h + margin / 2;
    int32_t x = LV_CLAMP(margin, middle - width / 2, lw_app_width() - width - margin);
    y = LV_CLAMP(margin, y, lw_app_height() - height - margin);
    lv_obj_set_pos(panel, x, y);

    lv_obj_t *arrow = lw_ui_box(lv_obj_get_parent(panel));
    lv_obj_set_size(arrow, arrow_w, arrow_h);
    lv_obj_set_pos(arrow, LV_CLAMP(x + margin, middle - arrow_w / 2, x + width - margin - arrow_w),
                   above ? y + height : y - arrow_h);
    if (above)
        lv_obj_add_flag(arrow, LV_OBJ_FLAG_USER_1);
    lv_obj_add_event_cb(arrow, draw_arrow, LV_EVENT_DRAW_MAIN, NULL);
}

static lv_obj_t *option_row(lv_obj_t *parent)
{
    lv_obj_t *row = lw_ui_box(parent);
    lv_obj_set_size(row, lv_pct(100), lw_px(48));
    lv_obj_set_style_bg_color(row, lv_color_hex(ROW), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(row, lw_px(16), 0);
    lv_obj_set_style_pad_column(row, lw_px(12), 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    return row;
}

lv_obj_t *lw_ui_switch_row(lv_obj_t *parent, const char *text, bool on,
                           lv_event_cb_t cb, void *user)
{
    lv_obj_t *row = option_row(parent);
    lv_obj_t *toggle = lv_switch_create(row);
    lv_obj_set_size(toggle, lw_px(38), lw_px(20));
    lv_obj_set_style_bg_color(toggle, lv_color_hex(0x6e7379), LV_PART_MAIN);
    lv_obj_set_style_bg_color(toggle, lv_color_hex(GREEN), LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(toggle, lv_color_hex(KNOB), LV_PART_KNOB);
    lv_obj_set_style_bg_color(toggle, lv_color_white(), LV_PART_KNOB | LV_STATE_CHECKED);
    if (on)
        lv_obj_add_state(toggle, LV_STATE_CHECKED);
    lv_obj_add_event_cb(toggle, cb, LV_EVENT_VALUE_CHANGED, user);
    lv_label_set_text(lv_label_create(row), text);
    return toggle;
}

lv_obj_t *lw_ui_item(lv_obj_t *parent, const char *text, bool selected,
                     lv_event_cb_t cb, void *user)
{
    lv_obj_t *row = option_row(parent);
    lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
    if (!selected)
        lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_label_set_text(lv_label_create(row), text);
    lv_obj_add_event_cb(row, cb, LV_EVENT_CLICKED, user);
    return row;
}

lv_obj_t *lw_ui_radio_group(lv_obj_t *parent)
{
    lv_obj_t *group = option_row(parent);
    lv_obj_set_style_pad_column(group, 0, 0);
    return group;
}

lv_obj_t *lw_ui_radio(lv_obj_t *group, const char *text, bool selected,
                      lv_event_cb_t cb, void *user)
{
    lv_obj_t *choice = lw_ui_box(group);
    lv_obj_set_height(choice, lv_pct(100));
    lv_obj_set_flex_grow(choice, 1);
    lv_obj_add_flag(choice, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_pad_column(choice, lw_px(12), 0);
    lv_obj_set_flex_flow(choice, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(choice, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *ring = lw_ui_box(choice);
    lv_obj_set_size(ring, lw_px(22), lw_px(22));
    lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
    if (selected) {
        lv_obj_set_style_bg_color(ring, lv_color_hex(GREEN), 0);
        lv_obj_set_style_bg_opa(ring, LV_OPA_COVER, 0);
        lv_obj_t *dot = lw_ui_box(ring);
        lv_obj_set_size(dot, lw_px(11), lw_px(11));
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, lv_color_hex(TEXT), 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        lv_obj_center(dot);
    } else {
        lv_obj_set_style_border_width(ring, lw_px(2), 0);
        lv_obj_set_style_border_color(ring, lv_color_hex(TEXT), 0);
    }
    lv_label_set_text(lv_label_create(choice), text);
    lv_obj_add_event_cb(choice, cb, LV_EVENT_CLICKED, user);
    return choice;
}

typedef struct {
    void (*on_yes)(void *user);
    void *user;
    lv_timer_t *timeout; /* of a dialog without buttons */
} confirm_t;

static void on_confirm_deleted(lv_event_t *e)
{
    confirm_t *confirm = lv_event_get_user_data(e);
    if (confirm->timeout)
        lv_timer_delete(confirm->timeout);
    g_free(confirm);
}

static void on_confirm(lv_event_t *e)
{
    lv_obj_t *sheet = lv_event_get_user_data(e);
    lv_obj_t *button = lv_event_get_current_target_obj(e);
    confirm_t *confirm = lv_obj_get_user_data(sheet);
    lv_obj_add_flag(sheet, LV_OBJ_FLAG_HIDDEN);
    lv_obj_delete_async(sheet);
    if (lv_obj_has_flag(button, LV_OBJ_FLAG_USER_1) && confirm->on_yes)
        confirm->on_yes(confirm->user);
}

static void on_timeout(lv_timer_t *timer)
{
    lv_obj_delete(lv_timer_get_user_data(timer));
}

static lv_obj_t *dialog_button(lv_obj_t *parent, const char *text, lv_obj_t *sheet)
{
    lv_obj_t *button = lw_ui_box(parent);
    lv_obj_set_height(button, lw_px(44));
    lv_obj_set_flex_grow(button, 1);
    lv_obj_add_flag(button, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(button, lw_px(4), 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(ROW), 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(TEXT), LV_STATE_PRESSED);
    lv_obj_set_style_text_color(button, lv_color_hex(PANEL), LV_STATE_PRESSED);
    lv_obj_t *label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_obj_center(label);
    lv_obj_add_event_cb(button, on_confirm, LV_EVENT_CLICKED, sheet);
    return button;
}

void lw_ui_confirm(const char *title, const char *message,
                   void (*on_yes)(void *user), void *user)
{
    confirm_t *confirm = g_new0(confirm_t, 1);
    confirm->on_yes = on_yes;
    confirm->user = user;

    /* The screen is dimmed, and takes no presses meanwhile. */
    lv_obj_t *sheet = lw_ui_box(lv_layer_top());
    lv_obj_set_size(sheet, lw_app_width(), lw_app_height());
    lv_obj_add_flag(sheet, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(sheet, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(sheet, LV_OPA_30, 0);
    lv_obj_set_user_data(sheet, confirm);
    lv_obj_add_event_cb(sheet, on_confirm_deleted, LV_EVENT_DELETE, confirm);

    lv_obj_t *panel = lw_ui_box(sheet);
    lv_obj_set_size(panel, lw_px(440), LV_SIZE_CONTENT);
    lv_obj_center(panel);
    lv_obj_set_style_radius(panel, lw_px(8), 0);
    lv_obj_set_style_bg_color(panel, lv_color_hex(PANEL), 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_90, 0);
    lv_obj_set_style_pad_all(panel, lw_px(32), 0);
    lv_obj_set_style_pad_row(panel, lw_px(12), 0);
    lv_obj_set_style_text_color(panel, lv_color_hex(TEXT), 0);
    lv_obj_set_style_text_font(panel, lw_font(18), 0);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);

    lv_obj_t *heading = lv_label_create(panel);
    lv_obj_set_width(heading, lv_pct(100));
    lv_label_set_text(heading, title);
    lv_obj_set_style_text_font(heading, lw_font(20), 0);
    lv_obj_t *text = lv_label_create(panel);
    lv_obj_set_width(text, lv_pct(100));
    lv_label_set_text(text, message);

    if (!on_yes) {
        /* A notice: it goes away by itself, or on a click. */
        lv_obj_add_event_cb(sheet, on_confirm, LV_EVENT_CLICKED, sheet);
        confirm->timeout = lv_timer_create(on_timeout, 3000, sheet);
        return;
    }
    lv_obj_t *buttons = lw_ui_box(panel);
    lv_obj_set_size(buttons, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_top(buttons, lw_px(10), 0);
    lv_obj_set_style_pad_column(buttons, lw_px(21), 0);
    lv_obj_set_flex_flow(buttons, LV_FLEX_FLOW_ROW);
    dialog_button(buttons, "No", sheet);
    lv_obj_add_flag(dialog_button(buttons, "Yes", sheet), LV_OBJ_FLAG_USER_1);
}
