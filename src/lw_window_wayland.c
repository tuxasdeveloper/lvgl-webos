/* SPDX-License-Identifier: Apache-2.0
 *
 * The window on webOS, straight on Wayland. It is drawn in one of two ways:
 *
 * - OpenGL ES, when LVGL is built with its OpenGL ES renderer and EGL works:
 *   LVGL draws into a texture on an EGL context of the window, and each frame
 *   puts the texture on the window's EGL surface.
 * - Software, otherwise, or when CONFIG_FILE asks for it: LVGL draws into a buffer
 *   of a few lines, which is copied to a wl_shm buffer that the compositor
 *   takes. Between frames there is at most one screen-sized buffer. Another
 *   exists only while the compositor is still reading the last one and
 *   something changes.
 *
 * luna-surfacemanager identifies a window by the properties of its
 * wl_webos_shell surface. They are set before the first frame: until then it
 * would be a card without an app. */
#include "lvgl-webos/lw_app.h"
#include "lw_internal.h"

#include <glib.h>
#include <glib-unix.h>
#include <linux/input-event-codes.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>
#include "webos-shell-client-protocol.h"
#include "xdg-shell-client-protocol.h"

/* The OpenGL ES path needs LVGL's renderer and its EGL context code, which are
 * private API. */
#if LV_USE_DRAW_OPENGLES && LV_USE_EGL
#define LW_GL 1
#include <wayland-egl.h>
#include <lvgl_private/core/lv_refr_private.h>
#include <lvgl_private/core/lv_global.h>
#include <lvgl_private/draw/lv_draw_private.h>
#include <lvgl_private/drivers/opengles/lv_opengles_egl_private.h>
#include <lvgl_private/drivers/opengles/lv_opengles_texture_private.h>
#else
#define LW_GL 0
#endif

#define BUFFERS 3
#define IDLE_MS 500
#define CONFIG_FILE "/etc/lvgl-webos.conf"
#define GL_TRIM_MS 4000

typedef struct {
    struct wl_buffer *wl;
    uint8_t *data;
    bool busy;          /* the compositor may be reading it */
    bool stale;         /* the area below is older than in the front buffer */
    lv_area_t stale_area;
} buffer_t;

static struct wl_display *wl;
static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct wl_registry *registry;
static uint32_t seat_name, seat_version;
static struct wl_shell *shell;
static struct xdg_wm_base *xdg;
static struct wl_webos_shell *webos_shell;

static struct wl_surface *surface;
static struct wl_webos_shell_surface *webos_surface;
static bool configured;
static bool hidden; /* unmapped: there is nothing to draw for */
static lv_display_t *display;
static int32_t width, height, stride;

static buffer_t buffers[BUFFERS];
static buffer_t *front; /* sent last; NULL if its contents are gone */
static buffer_t *back;  /* being drawn */
static lv_area_t damage;
static bool damaged;
static lv_timer_t *idle_timer;

/* ---- buffers ---- */

static void on_release(void *data, struct wl_buffer *wl_buffer)
{
    (void)wl_buffer;
    ((buffer_t *)data)->busy = false;
}
static const struct wl_buffer_listener buffer_listener = { on_release };

static bool buffer_create(buffer_t *buffer)
{
    size_t size = (size_t)stride * height;
    int fd = memfd_create("lvgl-webos", MFD_CLOEXEC);
    if (fd < 0)
        return false;
    void *data = MAP_FAILED;
    if (ftruncate(fd, size) == 0)
        data = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (data == MAP_FAILED) {
        close(fd);
        return false;
    }
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
    *buffer = (buffer_t){ .data = data };
    buffer->wl = wl_shm_pool_create_buffer(pool, 0, width, height, stride,
                                           WL_SHM_FORMAT_XRGB8888);
    wl_buffer_add_listener(buffer->wl, &buffer_listener, buffer);
    wl_shm_pool_destroy(pool);
    close(fd);
    return true;
}

static void buffer_destroy(buffer_t *buffer)
{
    wl_buffer_destroy(buffer->wl);
    munmap(buffer->data, (size_t)stride * height);
    *buffer = (buffer_t){ 0 };
}

static void copy_area(uint8_t *to, const uint8_t *from, int32_t from_stride,
                      const lv_area_t *area)
{
    size_t bytes = (size_t)lv_area_get_width(area) * 4;
    to += (size_t)area->y1 * stride + area->x1 * 4;
    for (int32_t y = area->y1; y <= area->y2; y++) {
        memcpy(to, from, bytes);
        to += stride;
        from += from_stride;
    }
}

static void add_area(lv_area_t *sum, bool *any, const lv_area_t *area)
{
    if (!*any) {
        *sum = *area;
        *any = true;
        return;
    }
    sum->x1 = LV_MIN(sum->x1, area->x1);
    sum->y1 = LV_MIN(sum->y1, area->y1);
    sum->x2 = LV_MAX(sum->x2, area->x2);
    sum->y2 = LV_MAX(sum->y2, area->y2);
}

/* A buffer that is free to draw in, holding what is on the screen. */
static buffer_t *begin_frame(void)
{
    if (front && !front->busy)
        return front;

    buffer_t *buffer = NULL;
    for (int i = 0; i < BUFFERS && !buffer; i++)
        if (buffers[i].data && !buffers[i].busy)
            buffer = &buffers[i];
    for (int i = 0; i < BUFFERS && !buffer; i++)
        if (!buffers[i].data && buffer_create(&buffers[i])) {
            buffer = &buffers[i];
            buffer->stale = true;
            buffer->stale_area = (lv_area_t){ 0, 0, width - 1, height - 1 };
        }
    /* The compositor holds them all: drawing in an old one can only tear. */
    for (int i = 0; i < BUFFERS && !buffer; i++)
        if (buffers[i].data && &buffers[i] != front)
            buffer = &buffers[i];
    if (!buffer)
        return front;

    if (front && buffer->stale) {
        const lv_area_t *area = &buffer->stale_area;
        copy_area(buffer->data, front->data + (size_t)area->y1 * stride + area->x1 * 4,
                  stride, area);
    }
    buffer->stale = false;
    return buffer;
}

static void end_frame(void)
{
    wl_surface_attach(surface, back->wl, 0, 0);
    wl_surface_damage(surface, damage.x1, damage.y1, lv_area_get_width(&damage),
                      lv_area_get_height(&damage));
    wl_surface_commit(surface);
    wl_display_flush(wl);

    for (int i = 0; i < BUFFERS; i++)
        if (buffers[i].data && &buffers[i] != back)
            add_area(&buffers[i].stale_area, &buffers[i].stale, &damage);
    back->busy = true;
    front = back;
    back = NULL;
    damaged = false;
    lv_timer_reset(idle_timer);
    lv_timer_resume(idle_timer);
}

static void flush(lv_display_t *disp, const lv_area_t *area, uint8_t *pixels)
{
    /* A buffer attached now would map the window again. */
    if (hidden) {
        lv_display_flush_ready(disp);
        return;
    }
    if (!back)
        back = begin_frame();
    if (back) {
        copy_area(back->data, pixels,
                  lv_draw_buf_width_to_stride(lv_area_get_width(area),
                                              LV_COLOR_FORMAT_XRGB8888), area);
        add_area(&damage, &damaged, area);
        if (lv_display_flush_is_last(disp))
            end_frame();
    }
    lv_display_flush_ready(disp);
}

/* Nothing was drawn for a while: give back the buffers the compositor has
 * finished with. If that includes the last one, the next frame starts anew. */
static void on_idle(lv_timer_t *timer)
{
    bool all_free = true;
    for (int i = 0; i < BUFFERS; i++) {
        if (!buffers[i].data)
            continue;
        if (buffers[i].busy) {
            all_free &= &buffers[i] == front;
            continue;
        }
        if (&buffers[i] == front)
            front = NULL;
        buffer_destroy(&buffers[i]);
    }
    wl_display_flush(wl);
    malloc_trim(0);
    if (all_free)
        lv_timer_pause(timer);
}

static void on_refresh_start(lv_event_t *e)
{
    (void)e;
    if (!front && !hidden)
        lv_obj_invalidate(lv_display_get_screen_active(display));
}

static void shm_start(lv_display_t *created)
{
    lv_display_set_color_format(created, LV_COLOR_FORMAT_XRGB8888);
    uint32_t size = stride * LV_MAX(height / 20, 1);
    lv_display_set_buffers(created, malloc(size), NULL, size, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(created, flush);
    lv_display_add_event_cb(created, on_refresh_start, LV_EVENT_REFR_START, NULL);
    idle_timer = lv_timer_create(on_idle, IDLE_MS, NULL);
    lv_timer_pause(idle_timer);
}

/* ---- OpenGL ES ---- */

#if LW_GL
static struct wl_egl_window *egl_window;
static lv_opengles_egl_t *egl;
static lv_opengles_texture_t texture;
static lv_timer_t *trim_timer;

static void *egl_create_window(void *data, const lv_egl_native_window_properties_t *props)
{
    (void)data; (void)props;
    egl_window = wl_egl_window_create(surface, width, height);
    return egl_window;
}
static void egl_destroy_window(void *data, void *native_window)
{
    (void)data; (void)native_window;
    if (egl_window)
        wl_egl_window_destroy(egl_window);
    egl_window = NULL;
}
static size_t egl_select_config(void *data, const lv_egl_config_t *configs, size_t count)
{
    return lv_opengles_egl_display_select_config(data, configs, count);
}
/* eglSwapBuffers has committed the frame. */
static void egl_flip(void *data, bool vsync)
{
    (void)data; (void)vsync;
}

/* The draw unit has drawn into the display's texture. The swap interval is 0,
 * so a swap does not wait for the compositor: a window it does not show, such
 * as a minimized card, keeps its main loop running. LVGL's refresh period
 * paces the frames. */
static void egl_flush(lv_display_t *disp, const lv_area_t *area, uint8_t *pixels)
{
    (void)area; (void)pixels;
    /* A swap now would map the window again. */
    if (lv_display_flush_is_last(disp) && !hidden) {
        lv_opengles_texture_render_display(&texture, disp);
        lv_opengles_egl_update(egl);
        lv_timer_reset(trim_timer);
        lv_timer_resume(trim_timer);
    }
    lv_display_flush_ready(disp);
}

static int32_t idle_dispatch(lv_draw_unit_t *unit, lv_layer_t *layer)
{
    (void)unit; (void)layer;
    return LV_DRAW_UNIT_IDLE;
}

/* lv_init() has created the OpenGL ES draw unit, and it takes every task. With
 * no context its GL calls would fail, so the software unit takes them all. */
static void disable_gl_draw_unit(void)
{
    for (lv_draw_unit_t *unit = LV_GLOBAL_DEFAULT()->draw_info.unit_head; unit; unit = unit->next)
        if (unit->name && !strcmp(unit->name, "OPENGLES")) {
            unit->evaluate_cb = NULL;
            unit->dispatch_cb = idle_dispatch;
        }
}

/* Draws a small texture into another and deletes both. The driver holds on to
 * the last texture and target it drew with until it draws with others. */
static void egl_drop_last(void)
{
    const lv_area_t area = { 0, 0, 15, 15 };
    GLuint small[2], framebuffer;
    glGenTextures(2, small);
    for (int i = 0; i < 2; i++) {
        glBindTexture(GL_TEXTURE_2D, small[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 16, 16, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    }
    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, small[0], 0);
    lv_opengles_viewport(0, 0, 16, 16);
    lv_opengles_render_texture(small[1], &area, LV_OPA_COVER, 16, 16, &area, false, false);
    glFinish();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &framebuffer);
    glDeleteTextures(2, small);
}

/* Some time after the last frame, or after the window was hidden. Mesa keeps
 * deleted buffers for reuse, and frees those older than two seconds only when it
 * deletes another, which an idle app never does. The shaders are compiled by
 * now; the compiler comes back by itself if one more is needed. */
static void on_trim(lv_timer_t *timer)
{
    lv_timer_pause(timer);
    glReleaseShaderCompiler();
    egl_drop_last();
    malloc_trim(0);
}

static bool egl_start(lv_display_t *created)
{
    lv_opengles_egl_set_display_color_format(created);
    const lv_egl_interface_t interface = {
        .select_config = egl_select_config,
        .driver_data = created,
        .native_display = wl,
        .create_window_cb = egl_create_window,
        .destroy_window_cb = egl_destroy_window,
        .flip_cb = egl_flip,
        .egl_platform = EGL_PLATFORM_WAYLAND_KHR,
    };
    egl = lv_opengles_egl_context_create(&interface);
    if (!egl)
        return false;
    texture.is_texture_owner = true;
    if (lv_opengles_texture_reshape(&texture, created, width, height) != LV_RESULT_OK) {
        lv_opengles_egl_context_destroy(egl);
        egl = NULL;
        return false;
    }
    lv_display_set_flush_cb(created, egl_flush);
    /* An image is drawn from its texture. The decoded pixels are only needed to
     * make that, so they are not kept as well. */
    lv_image_cache_resize(0, true);
    trim_timer = lv_timer_create(on_trim, GL_TRIM_MS, NULL);
    lv_timer_pause(trim_timer);
    return true;
}

/* A hidden window keeps the context with its shaders, but none of the memory
 * that grows with the screen: the buffers of the EGL surface, the texture LVGL
 * draws into and those of the images. */
static void egl_release(void)
{
    lv_image_cache_drop(NULL);
    glDeleteTextures(1, &texture.texture_id);
    texture.texture_id = 0;
    eglMakeCurrent(egl->egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, egl->egl_context);
    eglDestroySurface(egl->egl_display, egl->egl_surface);
    egl->egl_surface = EGL_NO_SURFACE;
    egl_destroy_window(NULL, NULL);
    egl->native_window = 0;
    /* Mesa forgets a destroyed surface when a context is made current. */
    eglMakeCurrent(egl->egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglMakeCurrent(egl->egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, egl->egl_context);
    egl_drop_last();
    lv_timer_reset(trim_timer);
    lv_timer_resume(trim_timer);
}

static bool egl_restore(void)
{
    egl->native_window = (EGLNativeWindowType)egl_create_window(NULL, NULL);
    if (!egl->native_window)
        return false;
    egl->egl_surface = eglCreateWindowSurface(egl->egl_display, egl->egl_config,
                                              egl->native_window, NULL);
    if (egl->egl_surface == EGL_NO_SURFACE ||
        !eglMakeCurrent(egl->egl_display, egl->egl_surface, egl->egl_surface, egl->egl_context))
        return false;
    eglSwapInterval(egl->egl_display, 0);
    return lv_opengles_texture_reshape(&texture, display, width, height) == LV_RESULT_OK;
}
#endif

#if LW_GL
/* What LW_RENDERER says, else CONFIG_FILE for this app, else for all apps. */
static bool software_wanted(const char *app_id)
{
    char *renderer = g_strdup(getenv("LW_RENDERER"));
    GKeyFile *file = g_key_file_new();
    if (!renderer && g_key_file_load_from_file(file, CONFIG_FILE, G_KEY_FILE_NONE, NULL)) {
        renderer = g_key_file_get_string(file, "renderer", app_id, NULL);
        if (!renderer)
            renderer = g_key_file_get_string(file, "renderer", "default", NULL);
    }
    bool software = renderer && !strcmp(g_strstrip(renderer), "software");
    g_key_file_free(file);
    g_free(renderer);
    return software;
}
#endif

/* OpenGL ES if it can and may, software if not. */
static const char *start_rendering(lv_display_t *created, const char *app_id)
{
    (void)app_id;
#if LW_GL
    if (!software_wanted(app_id) && egl_start(created))
        return "OpenGL ES";
    disable_gl_draw_unit();
#endif
    shm_start(created);
    return "software";
}

/* ---- input ---- */

static lv_indev_t *pointer, *wheel, *keyboard;
static lv_point_t position;
static bool pressed, wheel_pressed;
static int32_t wheel_steps;
static double wheel_distance;
static int32_t finger = -1; /* the touch point that acts as the pointer */
static uint32_t key;

static struct wl_pointer *wl_pointer;
static struct wl_touch *wl_touch;
static struct wl_keyboard *wl_keyboard;
static struct wl_surface *cursor;

static int keymap_fd = -1; /* compiled when the first key is pressed */
static uint32_t keymap_size;
static struct xkb_state *xkb;
static uint32_t modifiers[4];
static int32_t repeat_rate = 25, repeat_delay = 600;
static uint32_t repeat_code;
static guint repeat_timer;

static void read_pointer(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    data->point = position;
    data->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static void read_wheel(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    data->enc_diff = wheel_steps;
    data->state = wheel_pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    wheel_steps = 0;
}

static void read_keyboard(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    data->key = key;
    data->state = key ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static void move_to(wl_fixed_t x, wl_fixed_t y)
{
    position.x = LV_CLAMP(0, wl_fixed_to_int(x), width - 1);
    position.y = LV_CLAMP(0, wl_fixed_to_int(y), height - 1);
}

static void press(bool down)
{
    pressed = down;
    lv_indev_read(pointer);
}

/* luna-surfacemanager draws its own arrow for the hotspot 255, 255. The surface
 * stays empty: with contents, it could be taken for a window. */
static void show_cursor(uint32_t serial)
{
    if (!cursor)
        cursor = wl_compositor_create_surface(compositor);
    wl_pointer_set_cursor(wl_pointer, serial, cursor, 255, 255);
}

static void on_pointer_enter(void *data, struct wl_pointer *p, uint32_t serial,
                             struct wl_surface *s, wl_fixed_t x, wl_fixed_t y)
{
    (void)data; (void)p; (void)s;
    show_cursor(serial);
    move_to(x, y);
}
static void on_pointer_leave(void *data, struct wl_pointer *p, uint32_t serial,
                             struct wl_surface *s)
{
    (void)data; (void)p; (void)serial; (void)s;
    if (pressed)
        press(false);
}
static void on_pointer_motion(void *data, struct wl_pointer *p, uint32_t time,
                              wl_fixed_t x, wl_fixed_t y)
{
    (void)data; (void)p; (void)time;
    move_to(x, y);
    lv_indev_read(pointer);
}
static void on_pointer_button(void *data, struct wl_pointer *p, uint32_t serial,
                              uint32_t time, uint32_t button, uint32_t state)
{
    (void)data; (void)p; (void)serial; (void)time;
    if (button == BTN_LEFT) {
        press(state == WL_POINTER_BUTTON_STATE_PRESSED);
    } else if (button == BTN_MIDDLE) {
        wheel_pressed = state == WL_POINTER_BUTTON_STATE_PRESSED;
        lv_indev_read(wheel);
    }
}
static void on_pointer_axis(void *data, struct wl_pointer *p, uint32_t time,
                            uint32_t axis, wl_fixed_t value)
{
    (void)data; (void)p; (void)time;
    if (axis != WL_POINTER_AXIS_VERTICAL_SCROLL)
        return;
    /* A notch of a wheel is a distance of 10, or 15 with some compositors. */
    wheel_distance += wl_fixed_to_double(value);
    wheel_steps = (int32_t)(wheel_distance / 10);
    if (wheel_steps) {
        wheel_distance = 0;
        lv_indev_read(wheel);
    }
}
static const struct wl_pointer_listener pointer_listener = {
    .enter = on_pointer_enter,
    .leave = on_pointer_leave,
    .motion = on_pointer_motion,
    .button = on_pointer_button,
    .axis = on_pointer_axis,
};

static void on_touch_down(void *data, struct wl_touch *t, uint32_t serial, uint32_t time,
                          struct wl_surface *s, int32_t id, wl_fixed_t x, wl_fixed_t y)
{
    (void)data; (void)t; (void)serial; (void)time; (void)s;
    if (finger >= 0)
        return;
    finger = id;
    move_to(x, y);
    press(true);
}
static void on_touch_up(void *data, struct wl_touch *t, uint32_t serial, uint32_t time,
                        int32_t id)
{
    (void)data; (void)t; (void)serial; (void)time;
    if (id != finger)
        return;
    finger = -1;
    press(false);
}
static void on_touch_motion(void *data, struct wl_touch *t, uint32_t time, int32_t id,
                            wl_fixed_t x, wl_fixed_t y)
{
    (void)data; (void)t; (void)time;
    if (id != finger)
        return;
    move_to(x, y);
    lv_indev_read(pointer);
}
static void on_touch_frame(void *data, struct wl_touch *t)
{
    (void)data; (void)t;
}
static void on_touch_cancel(void *data, struct wl_touch *t)
{
    (void)data; (void)t;
    if (finger >= 0) {
        finger = -1;
        press(false);
    }
}
static const struct wl_touch_listener touch_listener = {
    .down = on_touch_down,
    .up = on_touch_up,
    .motion = on_touch_motion,
    .frame = on_touch_frame,
    .cancel = on_touch_cancel,
};

static void apply_modifiers(void)
{
    if (xkb)
        xkb_state_update_mask(xkb, modifiers[0], modifiers[1], modifiers[2], 0, 0,
                              modifiers[3]);
}

static bool load_keymap(void)
{
    if (xkb)
        return true;
    if (keymap_fd < 0)
        return false;
    char *text = mmap(NULL, keymap_size, PROT_READ, MAP_PRIVATE, keymap_fd, 0);
    if (text != MAP_FAILED) {
        struct xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_DEFAULT_INCLUDES);
        struct xkb_keymap *keymap = xkb_keymap_new_from_buffer(
            context, text, strnlen(text, keymap_size), XKB_KEYMAP_FORMAT_TEXT_V1,
            XKB_KEYMAP_COMPILE_NO_FLAGS);
        if (keymap)
            xkb = xkb_state_new(keymap);
        xkb_keymap_unref(keymap);
        xkb_context_unref(context);
        munmap(text, keymap_size);
    }
    close(keymap_fd);
    keymap_fd = -1;
    apply_modifiers();
    return xkb != NULL;
}

static uint32_t control_key(xkb_keysym_t symbol)
{
    switch (symbol) {
    case XKB_KEY_Right: return LV_KEY_RIGHT;
    case XKB_KEY_Left: return LV_KEY_LEFT;
    case XKB_KEY_Up: return LV_KEY_UP;
    case XKB_KEY_Down: return LV_KEY_DOWN;
    case XKB_KEY_Escape: return LV_KEY_ESC;
    case XKB_KEY_BackSpace: return LV_KEY_BACKSPACE;
    case XKB_KEY_Delete: return LV_KEY_DEL;
    case XKB_KEY_Return:
    case XKB_KEY_KP_Enter: return LV_KEY_ENTER;
    case XKB_KEY_Tab:
    case XKB_KEY_Page_Down: return LV_KEY_NEXT;
    case XKB_KEY_ISO_Left_Tab:
    case XKB_KEY_Page_Up: return LV_KEY_PREV;
    case XKB_KEY_Home: return LV_KEY_HOME;
    case XKB_KEY_End: return LV_KEY_END;
    default: return 0;
    }
}

static void type_key(uint32_t code)
{
    uint32_t value = control_key(xkb_state_key_get_one_sym(xkb, code));
    if (!value) {
        /* LVGL takes a character as its UTF-8 bytes. */
        char text[8] = "";
        int length = xkb_state_key_get_utf8(xkb, code, text, sizeof(text));
        if (length < 1 || length > 4 || (unsigned char)text[0] < ' ' || text[0] == 127)
            return;
        memcpy(&value, text, length);
    }
    key = value;
    lv_indev_read(keyboard);
    key = 0;
    lv_indev_read(keyboard);
}

static void stop_repeat(void)
{
    if (repeat_timer)
        g_source_remove(repeat_timer);
    repeat_timer = 0;
}

static gboolean on_repeat(gpointer first)
{
    type_key(repeat_code);
    if (!first)
        return G_SOURCE_CONTINUE;
    repeat_timer = g_timeout_add(LV_MAX(1000 / repeat_rate, 1), on_repeat, NULL);
    return G_SOURCE_REMOVE;
}

static void on_keymap(void *data, struct wl_keyboard *k, uint32_t format, int fd, uint32_t size)
{
    (void)data; (void)k;
    if (keymap_fd >= 0)
        close(keymap_fd);
    keymap_fd = -1;
    if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) {
        close(fd);
        return;
    }
    stop_repeat();
    xkb_state_unref(xkb);
    xkb = NULL;
    keymap_fd = fd;
    keymap_size = size;
}
static void on_keyboard_enter(void *data, struct wl_keyboard *k, uint32_t serial,
                              struct wl_surface *s, struct wl_array *keys)
{
    (void)data; (void)k; (void)serial; (void)s; (void)keys;
}
static void on_keyboard_leave(void *data, struct wl_keyboard *k, uint32_t serial,
                              struct wl_surface *s)
{
    (void)data; (void)k; (void)serial; (void)s;
    stop_repeat();
}
static void on_key(void *data, struct wl_keyboard *k, uint32_t serial, uint32_t time,
                   uint32_t code, uint32_t state)
{
    (void)data; (void)k; (void)serial; (void)time;
    code += 8; /* evdev to XKB */
    if (state != WL_KEYBOARD_KEY_STATE_PRESSED) {
        if (code == repeat_code)
            stop_repeat();
        return;
    }
    if (!load_keymap())
        return;
    stop_repeat();
    if (repeat_rate > 0 && xkb_keymap_key_repeats(xkb_state_get_keymap(xkb), code)) {
        repeat_code = code;
        repeat_timer = g_timeout_add(repeat_delay, on_repeat, GINT_TO_POINTER(1));
    }
    type_key(code);
}
static void on_modifiers(void *data, struct wl_keyboard *k, uint32_t serial, uint32_t down,
                         uint32_t latched, uint32_t locked, uint32_t group)
{
    (void)data; (void)k; (void)serial;
    modifiers[0] = down;
    modifiers[1] = latched;
    modifiers[2] = locked;
    modifiers[3] = group;
    apply_modifiers();
}
static void on_repeat_info(void *data, struct wl_keyboard *k, int32_t rate, int32_t delay)
{
    (void)data; (void)k;
    repeat_rate = rate;
    repeat_delay = delay;
}
static const struct wl_keyboard_listener keyboard_listener = {
    .keymap = on_keymap,
    .enter = on_keyboard_enter,
    .leave = on_keyboard_leave,
    .key = on_key,
    .modifiers = on_modifiers,
    .repeat_info = on_repeat_info,
};

static void on_capabilities(void *data, struct wl_seat *s, uint32_t capabilities)
{
    (void)data;
    if ((capabilities & WL_SEAT_CAPABILITY_POINTER) && !wl_pointer) {
        wl_pointer = wl_seat_get_pointer(s);
        wl_pointer_add_listener(wl_pointer, &pointer_listener, NULL);
    } else if (!(capabilities & WL_SEAT_CAPABILITY_POINTER) && wl_pointer) {
        wl_pointer_release(wl_pointer);
        wl_pointer = NULL;
        if (pressed)
            press(false);
    }
    if ((capabilities & WL_SEAT_CAPABILITY_TOUCH) && !wl_touch) {
        wl_touch = wl_seat_get_touch(s);
        wl_touch_add_listener(wl_touch, &touch_listener, NULL);
    } else if (!(capabilities & WL_SEAT_CAPABILITY_TOUCH) && wl_touch) {
        on_touch_cancel(NULL, wl_touch);
        wl_touch_release(wl_touch);
        wl_touch = NULL;
    }
    if ((capabilities & WL_SEAT_CAPABILITY_KEYBOARD) && !wl_keyboard) {
        wl_keyboard = wl_seat_get_keyboard(s);
        wl_keyboard_add_listener(wl_keyboard, &keyboard_listener, NULL);
    } else if (!(capabilities & WL_SEAT_CAPABILITY_KEYBOARD) && wl_keyboard) {
        stop_repeat();
        wl_keyboard_release(wl_keyboard);
        wl_keyboard = NULL;
    }
}
static void on_seat_name(void *data, struct wl_seat *s, const char *name)
{
    (void)data; (void)s; (void)name;
}
static const struct wl_seat_listener seat_listener = { on_capabilities, on_seat_name };

static lv_indev_t *add_input(lv_indev_type_t type, lv_indev_read_cb_t read)
{
    lv_indev_t *indev = lv_indev_create();
    lv_indev_set_type(indev, type);
    lv_indev_set_read_cb(indev, read);
    lv_indev_set_mode(indev, LV_INDEV_MODE_EVENT);
    return indev;
}

/* ---- window ---- */

static void on_shell_ping(void *data, struct wl_shell_surface *surface, uint32_t serial)
{
    (void)data;
    wl_shell_surface_pong(surface, serial);
}
static void on_shell_configure(void *data, struct wl_shell_surface *surface,
                         uint32_t edges, int32_t width, int32_t height)
{
    (void)data; (void)surface; (void)edges; (void)width; (void)height;
}
static void on_popup_done(void *data, struct wl_shell_surface *surface)
{
    (void)data; (void)surface;
}
static const struct wl_shell_surface_listener shell_listener = { on_shell_ping, on_shell_configure, on_popup_done };

static void on_state(void *data, struct wl_webos_shell_surface *s, uint32_t state)
{
    (void)data; (void)s; (void)state;
    /* Paint a frame when the app comes back to the front. */
    if (configured)
        lv_obj_invalidate(lv_screen_active());
}
static void on_position(void *data, struct wl_webos_shell_surface *s, int32_t x, int32_t y)
{
    (void)data; (void)s; (void)x; (void)y;
}
static void on_close(void *data, struct wl_webos_shell_surface *s)
{
    (void)data; (void)s;
    lw_app_window_closed();
}
static void on_exposed(void *data, struct wl_webos_shell_surface *s, struct wl_array *r)
{
    (void)data; (void)s; (void)r;
}
static void on_state_about(void *data, struct wl_webos_shell_surface *s, uint32_t state)
{
    (void)data; (void)s; (void)state;
}
static void on_addon(void *data, struct wl_webos_shell_surface *s, uint32_t status)
{
    (void)data; (void)s; (void)status;
}
static const struct wl_webos_shell_surface_listener webos_listener = {
    .state_changed = on_state,
    .position_changed = on_position,
    .close = on_close,
    .exposed = on_exposed,
    .state_about_to_change = on_state_about,
    .addon_status_changed = on_addon,
};

static void on_xdg_ping(void *data, struct xdg_wm_base *base, uint32_t serial)
{
    (void)data;
    xdg_wm_base_pong(base, serial);
}
static const struct xdg_wm_base_listener xdg_listener = { on_xdg_ping };

static void on_xdg_configure(void *data, struct xdg_surface *s, uint32_t serial)
{
    (void)data;
    xdg_surface_ack_configure(s, serial);
    configured = true;
}
static const struct xdg_surface_listener xdg_surface_listener = { on_xdg_configure };

/* webOS shows an app over the whole screen, whatever size it says here. */
static void on_toplevel_configure(void *data, struct xdg_toplevel *t, int32_t w, int32_t h,
                                  struct wl_array *states)
{
    (void)data; (void)t; (void)w; (void)h; (void)states;
}
static void on_toplevel_close(void *data, struct xdg_toplevel *t)
{
    (void)data; (void)t;
    lw_app_window_closed();
}
static const struct xdg_toplevel_listener toplevel_listener = {
    .configure = on_toplevel_configure,
    .close = on_toplevel_close,
};

lv_display_t *lw_window_create(const lw_app_config_t *config, const char *app_id,
                               int32_t w, int32_t h, lv_group_t *group)
{
    if (!compositor || !shm || !webos_shell || (!xdg && !shell)) {
        fprintf(stderr, "lvgl-webos: this is not a webOS compositor\n");
        return NULL;
    }
    width = w;
    height = h;
    stride = w * 4;

    lv_display_t *created = lv_display_create(w, h);
    display = created;

    pointer = add_input(LV_INDEV_TYPE_POINTER, read_pointer);
    wheel = add_input(LV_INDEV_TYPE_ENCODER, read_wheel);
    keyboard = add_input(LV_INDEV_TYPE_KEYPAD, read_keyboard);
    lv_indev_set_group(keyboard, group);
    /* A seat tells its devices once, as soon as it is bound. */
    if (seat_name)
        wl_seat_add_listener(wl_registry_bind(registry, seat_name, &wl_seat_interface,
                                              seat_version), &seat_listener, NULL);

    const char *title = config->title ? config->title : app_id;
    surface = wl_compositor_create_surface(compositor);
    if (xdg) {
        xdg_wm_base_add_listener(xdg, &xdg_listener, NULL);
        struct xdg_surface *role = xdg_wm_base_get_xdg_surface(xdg, surface);
        xdg_surface_add_listener(role, &xdg_surface_listener, NULL);
        struct xdg_toplevel *toplevel = xdg_surface_get_toplevel(role);
        xdg_toplevel_add_listener(toplevel, &toplevel_listener, NULL);
        xdg_toplevel_set_title(toplevel, title);
        xdg_toplevel_set_app_id(toplevel, app_id);
    } else {
        struct wl_shell_surface *role = wl_shell_get_shell_surface(shell, surface);
        wl_shell_surface_add_listener(role, &shell_listener, NULL);
        wl_shell_surface_set_toplevel(role);
        configured = true;
    }

    webos_surface = wl_webos_shell_get_shell_surface(webos_shell, surface);
    wl_webos_shell_surface_add_listener(webos_surface, &webos_listener, NULL);
    wl_webos_shell_surface_set_property(webos_surface, "appId", app_id);
    wl_webos_shell_surface_set_property(webos_surface, "_WEBOS_WINDOW_TYPE",
                                        config->window_type ? config->window_type
                                                            : "_WEBOS_WINDOW_TYPE_CARD");
    wl_webos_shell_surface_set_property(webos_surface, "title", title);
    const char *display_id = getenv("DISPLAY_ID");
    if (display_id && *display_id)
        wl_webos_shell_surface_set_property(webos_surface, "displayAffinity", display_id);
    wl_surface_commit(surface);

    while (!configured)
        if (wl_display_roundtrip(wl) < 0)
            return NULL;

    /* The surface has its role and properties; EGL can take it now. */
    fprintf(stderr, "lvgl-webos: drawing with %s\n", start_rendering(created, app_id));
    return display;
}

/* As WebAppMgr hides a keepAlive web app: without a buffer the surface is
 * unmapped, and luna-surfacemanager keeps its item, hidden, until it is mapped
 * again. LVGL frames are dropped meanwhile. */
void lw_window_hide(void)
{
    if (hidden || !surface)
        return;
    hidden = true;
    wl_surface_attach(surface, NULL, 0, 0);
    wl_surface_commit(surface);
#if LW_GL
    if (egl) {
        /* Nothing may draw until the window shows again. */
        lv_inv_area(display, NULL);
        lv_display_enable_invalidation(display, false);
        egl_release();
    }
#endif
    wl_display_flush(wl);
}

/* The compositor has nothing of the window left: the next frame draws all of
 * it, and attaching that maps the window. */
void lw_window_show(void)
{
    if (!hidden)
        return;
#if LW_GL
    if (egl) {
        lv_display_enable_invalidation(display, true);
        if (!egl_restore()) {
            fprintf(stderr, "lvgl-webos: the window has no EGL surface\n");
            lw_app_quit();
            return;
        }
    }
#endif
    hidden = false;
    lv_obj_invalidate(lv_display_get_layer_bottom(display));
    lv_obj_invalidate(lv_display_get_screen_active(display));
    lv_obj_invalidate(lv_display_get_layer_top(display));
    lv_obj_invalidate(lv_display_get_layer_sys(display));
}

void lw_app_raise(void)
{
    if (webos_surface)
        wl_webos_shell_surface_set_state(webos_surface, WL_WEBOS_SHELL_SURFACE_STATE_FULLSCREEN);
}

void lw_app_minimize(void)
{
    if (webos_surface)
        wl_webos_shell_surface_set_state(webos_surface, WL_WEBOS_SHELL_SURFACE_STATE_MINIMIZED);
}

/* ---- connection ---- */

typedef struct {
    int32_t x, y; /* of its mode */
    int id;       /* webOS display ID, -1 if the compositor does not tell */
} output_t;

static int wanted_id;
static bool ids_known;
static output_t *found;

static void on_geometry(void *data, struct wl_output *output, int32_t x, int32_t y,
                        int32_t w, int32_t h, int32_t subpixel, const char *make,
                        const char *model, int32_t transform)
{
    (void)output; (void)x; (void)y; (void)w; (void)h; (void)subpixel; (void)make;
    (void)transform;
    output_t *out = data;
    if (!model || sscanf(model, "display_id=%d", &out->id) != 1)
        out->id = -1;
    ids_known |= out->id >= 0;
}
static void on_mode(void *data, struct wl_output *output, uint32_t flags, int32_t w,
                    int32_t h, int32_t refresh)
{
    (void)output; (void)refresh;
    output_t *out = data;
    if (!(flags & WL_OUTPUT_MODE_CURRENT))
        return;
    out->x = w;
    out->y = h;
    if (!found || out->id == wanted_id)
        if (out->id == wanted_id || out->id < 0)
            found = out;
}
static void on_output_done(void *data, struct wl_output *output)
{
    (void)data; (void)output;
}
static void on_output_scale(void *data, struct wl_output *output, int32_t factor)
{
    (void)data; (void)output; (void)factor;
}
static const struct wl_output_listener output_listener = {
    .geometry = on_geometry,
    .mode = on_mode,
    .done = on_output_done,
    .scale = on_output_scale,
};

static void on_global(void *data, struct wl_registry *r, uint32_t name,
                      const char *interface, uint32_t version)
{
    (void)data;
#define BIND(variable, type, limit) \
    if (!variable && !strcmp(interface, type##_interface.name)) \
        variable = wl_registry_bind(r, name, &type##_interface, LV_MIN(version, limit))
    BIND(compositor, wl_compositor, 1);
    BIND(shm, wl_shm, 1);
    BIND(shell, wl_shell, 1);
    BIND(xdg, xdg_wm_base, 1);
    BIND(webos_shell, wl_webos_shell, 2);
#undef BIND
    if (!seat_name && !strcmp(interface, wl_seat_interface.name)) {
        seat_name = name;
        seat_version = LV_MIN(version, 4);
    }
    if (!strcmp(interface, wl_output_interface.name))
        wl_output_add_listener(wl_registry_bind(r, name, &wl_output_interface,
                                                LV_MIN(version, 2)),
                               &output_listener, g_new0(output_t, 1));
}
static void on_global_remove(void *data, struct wl_registry *r, uint32_t name)
{
    (void)data; (void)r; (void)name;
}
static const struct wl_registry_listener registry_listener = { on_global, on_global_remove };

/* Not wl_display_dispatch(): that waits until there is an event for the default
 * queue, but what arrived may be for the queue Mesa has on this connection. */
static bool read_events(void)
{
    while (wl_display_prepare_read(wl) < 0)
        if (wl_display_dispatch_pending(wl) < 0)
            return false;
    return wl_display_read_events(wl) >= 0 && wl_display_dispatch_pending(wl) >= 0;
}

static gboolean on_readable(gint fd, GIOCondition condition, gpointer data)
{
    (void)fd; (void)data;
    if (((condition & (G_IO_HUP | G_IO_ERR)) && !(condition & G_IO_IN)) ||
        !read_events()) {
        fprintf(stderr, "lvgl-webos: the compositor has gone\n");
        lw_app_quit();
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

void lw_window_sync(void)
{
    /* Round trips may have left events behind that no longer wake the loop. */
    wl_display_dispatch_pending(wl);
    wl_display_flush(wl);
}

bool lw_window_open(int32_t *w, int32_t *h)
{
    /* Large blocks go back to the system when they are freed. */
    mallopt(M_MMAP_THRESHOLD, 128 * 1024);

    /* The compositor serves $XDG_RUNTIME_DIR/wayland-0 for webOS apps. On WSL2,
     * WAYLAND_DISPLAY of the environment points at WSLg's own compositor instead. */
    setenv("WAYLAND_DISPLAY", "wayland-0", 1);
    wl = wl_display_connect(NULL);
    if (!wl) {
        perror("lvgl-webos: wl_display_connect");
        return false;
    }
    const char *display_id = getenv("DISPLAY_ID");
    wanted_id = display_id ? atoi(display_id) : 0;
    registry = wl_display_get_registry(wl);
    wl_registry_add_listener(registry, &registry_listener, NULL);
    wl_display_roundtrip(wl); /* the globals */
    wl_display_roundtrip(wl); /* the outputs' properties */
    g_unix_fd_add(wl_display_get_fd(wl), G_IO_IN | G_IO_HUP | G_IO_ERR, on_readable, NULL);

    /* The boot manager starts the home app for every display the system may
     * have, connected or not. Without one there is nothing to draw on, so the
     * app takes no memory for it until the display appears. */
    if (!found && ids_known)
        malloc_trim(0);
    while (!found && ids_known && !lw_app_quitting()) {
        lw_window_sync();
        g_main_context_iteration(NULL, TRUE);
    }
    if (found) {
        *w = found->x;
        *h = found->y;
    }
    return !lw_app_quitting();
}
