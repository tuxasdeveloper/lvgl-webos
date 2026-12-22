cmake_minimum_required(VERSION 3.16)
project(lvgl_sample C)

find_package(PkgConfig REQUIRED)
pkg_check_modules(LVGL_WEBOS REQUIRED IMPORTED_TARGET lvgl-webos)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/output)
add_executable(lvgl_sample src/main.c)
target_link_libraries(lvgl_sample PRIVATE PkgConfig::LVGL_WEBOS)

# ares-package packages the output directory
file(COPY appinfo.json icon.png DESTINATION ${CMAKE_RUNTIME_OUTPUT_DIRECTORY})
