if(NOT DEFINED HOLDEM_ROOT)
    get_filename_component(HOLDEM_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
endif()

if(NOT DEFINED EUI_NEO_ROOT)
    set(EUI_NEO_ROOT "${HOLDEM_ROOT}/external/EUI-NEO")
endif()

if(NOT EXISTS "${EUI_NEO_ROOT}/CMakeLists.txt")
    message(FATAL_ERROR "EUI-NEO is unavailable at ${EUI_NEO_ROOT}. Initialize the Android submodule first.")
endif()

if(NOT DEFINED EUI_ANDROID_SDL2_DIR OR NOT EXISTS "${EUI_ANDROID_SDL2_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "EUI_ANDROID_SDL2_DIR must point to an SDL2 source directory.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(SDL_SHARED ON CACHE BOOL "Build SDL2 shared library for Android" FORCE)
set(SDL_STATIC OFF CACHE BOOL "Do not build SDL2 static library for Android" FORCE)
set(SDL_TEST OFF CACHE BOOL "Disable SDL2 tests" FORCE)
set(SDL_TESTS OFF CACHE BOOL "Disable SDL2 test programs" FORCE)
set(SDL2_DISABLE_INSTALL ON CACHE BOOL "Disable SDL2 install rules" FORCE)
set(SDL2_DISABLE_UNINSTALL ON CACHE BOOL "Disable SDL2 uninstall rules" FORCE)
add_subdirectory("${EUI_ANDROID_SDL2_DIR}" "${CMAKE_BINARY_DIR}/sdl2" EXCLUDE_FROM_ALL)

set(EUI_WINDOW_BACKEND sdl2 CACHE STRING "Android uses SDL2" FORCE)
set(EUI_RENDER_BACKEND vulkan CACHE STRING "Android uses Vulkan" FORCE)
set(EUI_DEPS_MODE auto CACHE STRING "Use predeclared SDL2 and bundled EUI dependencies" FORCE)
set(EUI_BUILD_APPS OFF CACHE BOOL "Do not build EUI desktop examples" FORCE)
set(EUI_BUILD_USER_APPS OFF CACHE BOOL "Do not scan EUI desktop apps" FORCE)
set(EUI_ENABLE_INSTALL OFF CACHE BOOL "Disable EUI install rules on Android" FORCE)
set(EUI_ENABLE_MODULES OFF CACHE BOOL "Keep the Android game build minimal" FORCE)

add_subdirectory("${EUI_NEO_ROOT}" "${CMAKE_BINARY_DIR}/eui-neo" EXCLUDE_FROM_ALL)

set(HOLDEM_BUILD_CLI OFF CACHE BOOL "Do not build the desktop CLI for Android" FORCE)
set(HOLDEM_BUILD_GUI OFF CACHE BOOL "The Android target owns the GUI entry point" FORCE)
set(HOLDEM_BUILD_SERVER OFF CACHE BOOL "Do not build the desktop server executable for Android" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "Do not build desktop tests for Android" FORCE)
add_subdirectory("${HOLDEM_ROOT}" "${CMAKE_BINARY_DIR}/holdem" EXCLUDE_FROM_ALL)
set_target_properties(holdem_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(main SHARED
    "${EUI_NEO_ROOT}/core/app/sdl2_app_main.cpp"
    "${HOLDEM_ROOT}/src/gui/app.cpp"
    "${HOLDEM_ROOT}/src/gui/app_online.cpp"
    "${HOLDEM_ROOT}/src/gui/app_settings.cpp"
    "${HOLDEM_ROOT}/src/gui/app_setup_view.cpp"
    "${HOLDEM_ROOT}/src/gui/app_views.cpp"
    "${HOLDEM_ROOT}/src/gui/local_host.cpp"
    "${HOLDEM_ROOT}/src/gui/presentation.cpp"
)

target_include_directories(main PRIVATE
    "${EUI_NEO_ROOT}"
    "${HOLDEM_ROOT}/include"
)
# app_online.cpp 的在线模式使用 RemoteSession，Android 目标必须像桌面 GUI
# 一样链接 client 库；同时把 server 库链入同一进程，供热点宿主模式启动。
# holdem_net/holdem_protocol 会作为其公共依赖传递进来。
target_link_libraries(main PRIVATE
    holdem_core holdem_client holdem_server_lib eui::neo SDL2::SDL2)
eui_neo_configure_app(main)
# EUI-NEO disables C++ exceptions in non-Debug builds. The Holdem protocol
# parser throws ProtocolError on malformed frames, so restore exceptions after
# EUI's target options for the Android entry point.
target_compile_options(main PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:-fexceptions>)
