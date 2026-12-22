/* SPDX-License-Identifier: Apache-2.0
 * A downloadable native app: a button that counts its presses. */
#include <lvgl-webos/lw_app.h>

static void on_click(lv_event_t *event)
{
    static unsigned count;
    lv_label_set_text_fmt(lv_event_get_user_data(event), "Pressed %u times", ++count);
}

int main(void)
{
    const lw_app_config_t config = { .id = "com.sample.lvgl", .title = "LVGL Sample" };
    if (!lw_app_init(&config))
        return 1;

    lv_obj_t *label = lv_label_create(lv_screen_active());
    lv_obj_set_style_text_font(label, lw_font(32), 0);
    lv_label_set_text(label, "Press the button");
    lv_obj_align(label, LV_ALIGN_CENTER, 0, -lw_px(60));

    lv_obj_t *button = lv_button_create(lv_screen_active());
    lv_obj_set_size(button, lw_px(240), lw_px(72));
    lv_obj_align(button, LV_ALIGN_CENTER, 0, lw_px(40));
    lv_obj_add_event_cb(button, on_click, LV_EVENT_CLICKED, label);
    lv_obj_t *text = lv_label_create(button);
    lv_label_set_text(text, "Press");
    lv_obj_center(text);

    lw_app_run();
    return 0;
}
