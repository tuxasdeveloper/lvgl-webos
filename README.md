# lvgl-webos

A small C library for native webOS apps drawn with LVGL, which talks Wayland to
the compositor itself. The home screen
[com.webos.app.home-lvgl](https://github.com/tuxasdeveloper/com.webos.app.home-lvgl)
is built on it.

| Header | What it gives you |
|---|---|
| `lw_app.h` | Full-screen window with the webOS app ID, relaunch and close from the application manager, main loop, sizes that scale with the screen |
| `lw_luna.h` | Luna calls and subscriptions |
| `lw_apps.h` | The launch points with their running state; launch (optionally with a callback once the app is up) and remove |
| `lw_ui.h` | App icon with badge, swipeable pages with indicators, popup with switches and radio buttons, dialog, in the colours of the webOS UI guide |
| `lw_store.h` | The app's settings, in its db8 kind `<app id>:1` (needs `database.operation`) |

## Building

The recipe and the `webos_lvgl_app` class are in the `meta-webos` layer of
[meta-webosose](https://github.com/tuxasdeveloper/meta-webosose) (branch
`wrynose`):

```sh
bitbake lvgl-webos
```

## A minimal app

`main.c`:

```c
#include <lvgl-webos/lw_app.h>

int main(void)
{
    const lw_app_config_t config = { .id = "com.example.hello", .title = "Hello" };
    if (!lw_app_init(&config))
        return 1;
    lv_obj_t *label = lv_label_create(lv_screen_active());
    lv_label_set_text(label, "Hello");
    lv_obj_center(label);
    lw_app_run();
    return 0;
}
```

`CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.16)
project(hello C)
find_package(PkgConfig REQUIRED)
pkg_check_modules(LW REQUIRED IMPORTED_TARGET lvgl-webos)
add_executable(hello main.c)
target_link_libraries(hello PRIVATE PkgConfig::LW)
set(APP_DIR "" CACHE PATH "Install directory of the webOS app")
install(TARGETS hello RUNTIME DESTINATION ${APP_DIR})
```

Recipe:

```
SUMMARY = "Hello"
LICENSE = "Apache-2.0"
LIC_FILES_CHKSUM = "file://${COMMON_LICENSE_DIR}/Apache-2.0;md5=89aea4e17d99a7cacdbeed46a0096b10"
SRC_URI = "file://main.c file://CMakeLists.txt"
S = "${UNPACKDIR}"

inherit cmake pkgconfig webos_lvgl_app

WEBOS_LVGL_APP_ID = "com.example.hello"
WEBOS_LVGL_APP_BINARY = "hello"
EXTRA_OECMAKE += "-DAPP_DIR=${WEBOS_LVGL_APP_DIR}"
```

The `webos_lvgl_app` class writes `appinfo.json` and the Luna role, permission
and manifest files. `WEBOS_LVGL_APP_PERMISSIONS` lists the Luna groups the app
may use. The default is only `application.operation`; an app that lists launch
points or removes apps has to add the groups for that, as the home app does.

Set `WEBOS_LVGL_APP_ICON` to a PNG in `${S}` for the app's own icon.
Without one the class uses a generic icon, because the application manager does
not list an app whose `appinfo.json` has no icon.

## Notes

* Stored settings arrive asynchronously: call `lw_store_open()` and read the
  values in its callback. Before that the store is empty.
* The app ID owns the db8 kind. Each instance borrows the plain app ID as a
  second bus name while it talks to db8, so instances on different displays
  share one record; give per-display values a key of their own.
* LVGL is built by the meta-oe `lvgl` recipe; the settings the library relies
  on are in `recipes-graphics/lvgl` of the `meta-webos` layer.

## Lifecycle

`lw_app_init()` and `lw_app_run()` handle all of it; `webos_lvgl_app` sets
`nativeLifeCycleInterfaceVersion` to 2, which the relaunch and close events need.

| What happens | What the library does |
|---|---|
| The application manager starts the app | Takes the app ID, bus name and display from `APP_ID`, `LS2_NAME` and `DISPLAY_ID`, and calls `registerApp` |
| The display has no output | Waits for it in `lw_app_init()`, before it creates anything |
| The app is launched again | Shows the window if it was hidden, raises it and calls `on_relaunch` |
| The compositor closes the window, as it does to the home screen when another app comes up | With `keep_alive`: hides the window and keeps running, as WebAppMgr does for a keepAlive web app. Without it: leaves `lw_app_run()` |
| `close` from the application manager, or `SIGTERM` | Leaves `lw_app_run()`, so that `main()` returns |
| The app calls `lw_app_hide()` | What `window.close()` does in a web app: hides the window with `keep_alive`, quits without it |
| Nothing happens | Sleeps until the next LVGL timer or event |

## Wayland

LVGL has a Wayland driver of its own. This library does not use it (as of LVGL
9.6) because it cannot set the webOS properties. LVGL is still built with that
driver, since only then does it build its EGL context code.

* The surface gets the `xdg_shell` role, or `wl_shell` where that is missing, and
  a `wl_webos_shell` surface with the properties `appId`, `_WEBOS_WINDOW_TYPE`,
  `title` and `displayAffinity`. They are set before the first frame: until then
  the compositor would take the window for a card without an app.
* Frames are drawn with OpenGL ES when LVGL has its OpenGL ES renderer and EGL
  works on the window: LVGL draws into a texture, which each frame puts on the
  window's EGL surface. LVGL opens `libEGL` and `libGLESv2` at run time.
* Otherwise, or when it is asked for, LVGL draws in software into a buffer of a
  few lines, and frames go to the compositor through `wl_shm`. The app's log says
  which: `lvgl-webos: drawing with OpenGL ES` or `... software`.
* The mouse pointer is an empty surface with the hotspot 255, 255, for which the
  compositor draws its own arrow. A cursor surface with a picture could be taken
  for a window.
* The compositor and the Wayland packages need no changes.

## Choosing software rendering

`/etc/lvgl-webos.conf` sets it for all apps or for one. An app reads it when it
starts, so close and launch the app after a change:

```ini
[renderer]
default=opengles
com.webos.app.home=software
```

In an image, `WEBOS_LVGL_RENDERER = "software"` in `webos-local.conf` sets the
default. `LW_RENDERER=software` or `LW_RENDERER=opengles` in the environment goes
before the file. OpenGL ES still falls back to software where EGL does not work.

## Saving memory

* OpenGL ES costs memory, part of which the driver allocates on the GPU, where
  the process's Pss does not show it. For the home screen on a Raspberry Pi 5,
  Pss and `drm-total-memory` of `/proc/PID/fdinfo` together are 36 to 44 MB while
  it shows and 26 MB while it is hidden. With software
  rendering it is 7 MB.
* With OpenGL ES the decoded images are not cached, since each has a texture. A
  hidden window gives up its EGL surface and all textures, and draws them again
  when it shows. Four seconds after the last frame the shader compiler and the
  buffers Mesa keeps for reuse are freed.
* In software, while nothing changes, the app keeps one screen-sized buffer, and
  only because the compositor still holds it. Anything that redraws all the time, such
  as a blinking cursor or an endless animation, keeps a second one.
* A PNG is unpacked into memory to be drawn. That is fine for icons; for a
  picture the size of the screen use LVGL's uncompressed `.bin` format, which it
  reads from the file line by line. `png2bin.py` of the home app converts one.
* `CONFIG_LV_CACHE_DEF_SIZE` in `recipes-graphics/lvgl` limits the unpacked
  images each app keeps.

## Desktop build

`-DLW_WEBOS=OFF` builds a desktop version with a fixed app list and no Luna, as a
subproject next to LVGL's sources. That one uses LVGL's SDL driver.

## Downloadable apps

[sample/com.sample.lvgl](sample/com.sample.lvgl) is an app to copy: it builds
with the NDK, is packaged with `ares-package` and installed with `ares-install`,
as in the webOS OSE tutorial on downloadable native apps.

## License

Apache License 2.0, see [LICENSE](LICENSE).
