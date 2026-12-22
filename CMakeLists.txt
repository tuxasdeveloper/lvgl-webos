# SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 3.16)
project(lvgl-webos VERSION 1.0.0 LANGUAGES C)

include(GNUInstallDirs)
find_package(PkgConfig REQUIRED)

option(LW_WEBOS "Build for webOS: Luna bus and webOS shell" ON)
set(WEBOS_SHELL_PROTOCOL_XML "" CACHE FILEPATH "webos-shell.xml from webos-wayland-extensions")
set(XDG_SHELL_PROTOCOL_XML "" CACHE FILEPATH "xdg-shell.xml from wayland-protocols")

pkg_check_modules(DEPS REQUIRED IMPORTED_TARGET glib-2.0)

add_library(lvgl-webos SHARED src/lw_app.c src/lw_apps.c src/lw_ui.c)
set_target_properties(lvgl-webos PROPERTIES VERSION ${PROJECT_VERSION} SOVERSION 1)
set_property(TARGET lvgl-webos PROPERTY C_STANDARD 11)
target_compile_options(lvgl-webos PRIVATE -Wall -Wextra -D_GNU_SOURCE)
target_include_directories(lvgl-webos PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_link_libraries(lvgl-webos PRIVATE PkgConfig::DEPS)

# The desktop build takes LVGL as a CMake target of the parent project.
if(TARGET lvgl)
    set(LVGL_LIB lvgl)
else()
    pkg_check_modules(LVGL REQUIRED IMPORTED_TARGET lvgl)
    set(LVGL_LIB PkgConfig::LVGL)
    # LVGL 9.6 puts its headers in lvgl/ of the include directory it names;
    # <lvgl.h> is found there, as with 9.4.
    foreach(dir ${LVGL_INCLUDE_DIRS})
        target_include_directories(lvgl-webos PUBLIC ${dir}/lvgl)
    endforeach()
    set(LVGL_CFLAGS -DLV_CONF_INCLUDE_SIMPLE)
    target_compile_definitions(lvgl-webos PUBLIC LV_CONF_INCLUDE_SIMPLE)
endif()
target_link_libraries(lvgl-webos PUBLIC ${LVGL_LIB})

if(LW_WEBOS)
    pkg_check_modules(WEBOS REQUIRED IMPORTED_TARGET luna-service2 pbnjson_c
        wayland-client wayland-egl xkbcommon)
    find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)
    foreach(xml ${WEBOS_SHELL_PROTOCOL_XML} ${XDG_SHELL_PROTOCOL_XML})
        get_filename_component(name ${xml} NAME_WE)
        set(header ${CMAKE_CURRENT_BINARY_DIR}/${name}-client-protocol.h)
        set(code ${CMAKE_CURRENT_BINARY_DIR}/${name}-protocol.c)
        add_custom_command(OUTPUT ${header} ${code}
            COMMAND ${WAYLAND_SCANNER} client-header ${xml} ${header}
            COMMAND ${WAYLAND_SCANNER} private-code ${xml} ${code}
            DEPENDS ${xml} VERBATIM)
        list(APPEND protocols ${header} ${code})
    endforeach()
    target_sources(lvgl-webos PRIVATE src/lw_luna.c src/lw_apps_luna.c
        src/lw_store_db8.c src/lw_window_wayland.c ${protocols})
    target_include_directories(lvgl-webos PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
    target_link_libraries(lvgl-webos PRIVATE PkgConfig::WEBOS)

    configure_file(lvgl-webos.pc.in lvgl-webos.pc @ONLY)
    install(TARGETS lvgl-webos LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR})
    install(DIRECTORY include/lvgl-webos DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    install(FILES default-icon.png DESTINATION ${CMAKE_INSTALL_DATADIR}/lvgl-webos)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/lvgl-webos.pc
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)
else()
    target_sources(lvgl-webos PRIVATE src/lw_luna_stub.c src/lw_apps_mock.c
        src/lw_store_file.c src/lw_window_desktop.c)
endif()
