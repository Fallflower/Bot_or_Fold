cmake_minimum_required(VERSION 3.14)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" HOLDEM_VERSION_FILE LIMIT_COUNT 1)
string(STRIP "${HOLDEM_VERSION_FILE}" HOLDEM_VERSION_FILE)
if(NOT HOLDEM_VERSION_FILE MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR
        "VERSION must contain a semantic version such as 1.0.0, got '${HOLDEM_VERSION_FILE}'")
endif()
project(Holdem VERSION ${HOLDEM_VERSION_FILE} LANGUAGES C CXX)

find_package(Threads REQUIRED)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(HOLDEM_BUILD_CLI "Build the command-line frontend" ON)
option(HOLDEM_BUILD_AGENT "Build the MCP stdio agent bridge" ON)
option(HOLDEM_BUILD_GUI "Build the EUI-NEO graphical frontend" ON)
option(HOLDEM_BUILD_SERVER "Build the authoritative game server" ON)
set(HOLDEM_VERSION "${PROJECT_VERSION}" CACHE STRING "Application version used in packages")
set(HOLDEM_APP_ICON "" CACHE FILEPATH "Generated ICO or ICNS derived from assets/icon.png")
string(REGEX MATCH "^[0-9]+(\\.[0-9]+)*" HOLDEM_BUNDLE_VERSION "${HOLDEM_VERSION}")
if(NOT HOLDEM_BUNDLE_VERSION)
    set(HOLDEM_BUNDLE_VERSION "${PROJECT_VERSION}")
endif()

if(DEFINED HOLDEM_ROOT)
    set(HOLDEM_RESOURCE_DIR "${HOLDEM_ROOT}/resources")
else()
    set(HOLDEM_RESOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/resources")
endif()
if(EXISTS "${HOLDEM_RESOURCE_DIR}")
    file(COPY "${HOLDEM_RESOURCE_DIR}" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}")
endif()

set(HOLDEM_CORE_SOURCES
    src/card.cpp
    src/handType.cpp
    src/handType_.cpp
    src/resource_locator.cpp
    src/pot_calculator.cpp
    src/player.cpp
    src/humanPlayer.cpp
    src/botPlayer.cpp
    src/baselineRanges.cpp
    src/holdemPostflop.cpp
    src/rangeModel.cpp
    src/game.cpp
    src/gameController.cpp
    src/position.cpp
    src/tableText.cpp
)

add_library(holdem_core STATIC ${HOLDEM_CORE_SOURCES})

# ============================================================================
# Include directories
# ============================================================================

target_include_directories(holdem_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
# 版本号只有一个来源：仓库根目录的 VERSION 文件。客户端握手、服务器
# 信息和发布包都读取同一个值，避免代码内的版本字符串与打包版本漂移。
target_compile_definitions(holdem_core PUBLIC
    HOLDEM_VERSION_STRING="${PROJECT_VERSION}")

# ============================================================================
# Compiler flags
# ============================================================================

# MSVC has no /Wextra equivalent, so keep the warning flags per compiler
# family instead of passing the GCC spelling to every generator. /utf-8 is
# required because the sources hold UTF-8 text (Chinese comments and the
# suit glyphs) while MSVC otherwise assumes the system code page, which
# breaks string literals with C2001/C4819. Every target that compiles a
# project source needs these, so they live in one variable rather than being
# repeated -- but they are applied per target, never via a directory-wide
# add_compile_options, so EUI-NEO's vendored build is left alone.
if(MSVC)
    set(HOLDEM_CXX_FLAGS /W4 /utf-8)
    set(HOLDEM_TEST_FLAGS /UNDEBUG)
else()
    set(HOLDEM_CXX_FLAGS -Wall -Wextra)
    # Release builds define NDEBUG, which would compile every assert() away and
    # turn the tests into no-ops. Keep assertions active for test targets.
    set(HOLDEM_TEST_FLAGS -UNDEBUG)
endif()

target_compile_options(holdem_core PRIVATE ${HOLDEM_CXX_FLAGS})
target_link_libraries(holdem_core PUBLIC Threads::Threads)

# ============================================================================
# Protocol and transport libraries (server/client shared, no GUI dependency)
# ============================================================================

add_library(holdem_protocol STATIC
    src/protocol/messages.cpp
)
target_include_directories(holdem_protocol PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
# nlohmann/json is vendored under external/json; mark it SYSTEM so its
# warnings never leak into project builds.
target_include_directories(holdem_protocol SYSTEM PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/external/json
)
target_link_libraries(holdem_protocol PUBLIC holdem_core)
target_compile_options(holdem_protocol PRIVATE ${HOLDEM_CXX_FLAGS})

add_library(holdem_net STATIC
    src/net/frame.cpp
    src/net/memory_transport.cpp
    src/net/framed_transport.cpp
    src/net/tcp.cpp
)
target_include_directories(holdem_net PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(holdem_net PUBLIC Threads::Threads)
if(WIN32)
    target_link_libraries(holdem_net PUBLIC ws2_32)
endif()
target_compile_options(holdem_net PRIVATE ${HOLDEM_CXX_FLAGS})

# ============================================================================
# Shared client library (GUI/CLI remote frontends)
# ============================================================================

add_library(holdem_client STATIC
    src/client/remote_session.cpp
    src/client/tcp_client_connection.cpp
)
target_include_directories(holdem_client PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(holdem_client PUBLIC
    holdem_core holdem_protocol holdem_net Threads::Threads)
target_compile_options(holdem_client PRIVATE ${HOLDEM_CXX_FLAGS})

# ============================================================================
# Authoritative game server
# ============================================================================

add_library(holdem_server_lib STATIC
    src/server/hand_history.cpp
    src/server/table.cpp
    src/server/room.cpp
    src/server/lobby.cpp
    src/server/connection.cpp
    src/server/server.cpp
)
target_include_directories(holdem_server_lib PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(holdem_server_lib PUBLIC
    holdem_core holdem_protocol holdem_net Threads::Threads)
target_compile_options(holdem_server_lib PRIVATE ${HOLDEM_CXX_FLAGS})

if(HOLDEM_BUILD_SERVER)
    add_executable(holdem_server
        src/server/main.cpp
    )
    target_link_libraries(holdem_server PRIVATE holdem_server_lib)
    target_compile_options(holdem_server PRIVATE ${HOLDEM_CXX_FLAGS})
endif()

# ============================================================================
# CLI application
# ============================================================================

if(HOLDEM_BUILD_CLI)
    add_executable(holdem_cli
        src/cli/main.cpp
        src/cli/online.cpp
    )
    target_link_libraries(holdem_cli PRIVATE holdem_core holdem_client)
    target_compile_options(holdem_cli PRIVATE ${HOLDEM_CXX_FLAGS})
endif()

# ============================================================================
# Agent bridge (MCP stdio server, headless)
# ============================================================================

if(HOLDEM_BUILD_AGENT)
    add_executable(holdem_agent
        src/agent/agent_session.cpp
        src/agent/mcp_server.cpp
    )
    target_link_libraries(holdem_agent PRIVATE holdem_client)
    target_compile_options(holdem_agent PRIVATE ${HOLDEM_CXX_FLAGS})
endif()

# ============================================================================
# EUI-NEO GUI application
# ============================================================================

if(HOLDEM_BUILD_GUI)
    if(APPLE)
        # The bundled libpng 1.6.43 CMake logic only disables ARM NEON when
        # TARGET_ARCH matches its ^(ARM|arm|aarch) regex. A Universal 2 build
        # sets CMAKE_OSX_ARCHITECTURES to "x86_64;arm64", which never matches,
        # so pngpriv.h auto-enables NEON (PNG_ARM_NEON_OPT=2) on the arm64
        # slice while the NEON objects are never built, breaking the link.
        # Keep the cache option for single-architecture macOS builds and force
        # the macros off on the target below for the universal case.
        set(PNG_ARM_NEON off CACHE STRING "Disable bundled libpng ARM NEON" FORCE)
    endif()
    add_subdirectory(external/EUI-NEO)

    if(APPLE AND TARGET png_static)
        target_compile_definitions(png_static PRIVATE
            PNG_ARM_NEON_OPT=0
            PNG_INTEL_SSE_OPT=0
        )
    endif()

    if(EUI_WINDOW_BACKEND STREQUAL "sdl2")
        set(HOLDEM_EUI_APP_MAIN external/EUI-NEO/core/app/sdl2_app_main.cpp)
    elseif(EUI_WINDOW_BACKEND STREQUAL "glfw")
        set(HOLDEM_EUI_APP_MAIN external/EUI-NEO/core/app/glfw_app_main.cpp)
    else()
        message(FATAL_ERROR "Unsupported EUI window backend: ${EUI_WINDOW_BACKEND}")
    endif()

    set(HOLDEM_GUI_PLATFORM_SOURCES)
    if(WIN32 AND HOLDEM_APP_ICON)
        if(NOT EXISTS "${HOLDEM_APP_ICON}")
            message(FATAL_ERROR "HOLDEM_APP_ICON does not exist: ${HOLDEM_APP_ICON}")
        endif()
        file(TO_NATIVE_PATH "${HOLDEM_APP_ICON}" HOLDEM_WINDOWS_ICON_NATIVE)
        string(REPLACE "\\" "\\\\" HOLDEM_WINDOWS_ICON_RC "${HOLDEM_WINDOWS_ICON_NATIVE}")
        configure_file(
            packaging/windows/app-icon.rc.in
            "${CMAKE_CURRENT_BINARY_DIR}/holdem_app_icon.rc"
            @ONLY
        )
        list(APPEND HOLDEM_GUI_PLATFORM_SOURCES
            "${CMAKE_CURRENT_BINARY_DIR}/holdem_app_icon.rc")
    elseif(APPLE AND HOLDEM_APP_ICON)
        if(NOT EXISTS "${HOLDEM_APP_ICON}")
            message(FATAL_ERROR "HOLDEM_APP_ICON does not exist: ${HOLDEM_APP_ICON}")
        endif()
        set_source_files_properties("${HOLDEM_APP_ICON}" PROPERTIES
            MACOSX_PACKAGE_LOCATION "Resources")
        list(APPEND HOLDEM_GUI_PLATFORM_SOURCES "${HOLDEM_APP_ICON}")
    endif()

    add_executable(holdem_gui
        ${HOLDEM_EUI_APP_MAIN}
        src/gui/app.cpp
        src/gui/app_online.cpp
        src/gui/app_settings.cpp
        src/gui/app_setup_view.cpp
        src/gui/app_views.cpp
        src/gui/local_host.cpp
        src/gui/presentation.cpp
        ${HOLDEM_GUI_PLATFORM_SOURCES}
    )
    if(WIN32)
        set_target_properties(holdem_gui PROPERTIES
            OUTPUT_NAME "Bot or Fold"
            WIN32_EXECUTABLE TRUE)
        if(MINGW)
            target_link_options(holdem_gui PRIVATE -static-libgcc -static-libstdc++)
        endif()
    elseif(APPLE)
        configure_file(
            packaging/macos/Info.plist.in
            "${CMAKE_CURRENT_BINARY_DIR}/BotOrFold-Info.plist"
            @ONLY
        )
        set_target_properties(holdem_gui PROPERTIES
            OUTPUT_NAME "Bot or Fold"
            MACOSX_BUNDLE TRUE
            MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_BINARY_DIR}/BotOrFold-Info.plist"
            MACOSX_BUNDLE_BUNDLE_NAME "Bot or Fold"
            MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.fallflower.botorfold"
            MACOSX_BUNDLE_ICON_FILE "BotOrFold.icns"
            MACOSX_BUNDLE_SHORT_VERSION_STRING "${HOLDEM_VERSION}")
    else()
        set_target_properties(holdem_gui PROPERTIES OUTPUT_NAME "bot-or-fold")
    endif()
    target_link_libraries(holdem_gui PRIVATE holdem_core holdem_client holdem_server_lib)
    target_compile_options(holdem_gui PRIVATE ${HOLDEM_CXX_FLAGS})
    eui_neo_configure_app(holdem_gui)
    # EUI-NEO 在非 Debug 配置中关闭 C++ 异常，但 Holdem 的协议头使用
    # try/throw；AppleClang 会在解析阶段直接报错。EUI 的选项先加入，
    # 这里随后重新启用异常，保证最后一个选项生效。
    target_compile_options(holdem_gui PRIVATE
        $<$<COMPILE_LANGUAGE:CXX>:-fexceptions>)
    add_custom_command(TARGET holdem_gui POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "$<TARGET_FILE_DIR:holdem_gui>/assets"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/external/EUI-NEO/assets"
            "$<TARGET_FILE_DIR:holdem_gui>/assets"
        COMMAND ${CMAKE_COMMAND} -E remove -f
            "$<TARGET_FILE_DIR:holdem_gui>/assets/icon.png"
            "$<TARGET_FILE_DIR:holdem_gui>/assets/icon.ico"
            "$<TARGET_FILE_DIR:holdem_gui>/assets/icon.svg"
    )
    eui_neo_copy_app_assets(holdem_gui
        "${CMAKE_CURRENT_SOURCE_DIR}/assets"
    )
    add_custom_command(TARGET holdem_gui POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/resources"
            "$<TARGET_FILE_DIR:holdem_gui>/resources"
    )

    # 将项目协议和第三方声明放在应用内，确保每个平台的安装包都携带许可。
    set(HOLDEM_LEGAL_DIR "${CMAKE_CURRENT_BINARY_DIR}/legal")
    file(MAKE_DIRECTORY "${HOLDEM_LEGAL_DIR}")
    configure_file(LICENSE "${HOLDEM_LEGAL_DIR}/LICENSE" COPYONLY)
    configure_file(THIRD_PARTY_NOTICES.md
        "${HOLDEM_LEGAL_DIR}/THIRD_PARTY_NOTICES.md" COPYONLY)
    file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/packaging/licenses/"
        DESTINATION "${HOLDEM_LEGAL_DIR}/third-party")
    add_custom_command(TARGET holdem_gui POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${HOLDEM_LEGAL_DIR}" "$<TARGET_FILE_DIR:holdem_gui>/licenses")
    if(APPLE)
        set(HOLDEM_LICENSE_DEST "Bot or Fold.app/Contents/Resources/licenses")
    elseif(WIN32)
        set(HOLDEM_LICENSE_DEST "licenses")
    else()
        set(HOLDEM_LICENSE_DEST "bin/licenses")
    endif()
    install(DIRECTORY "${HOLDEM_LEGAL_DIR}/" DESTINATION "${HOLDEM_LICENSE_DEST}")

    if(APPLE)
        install(TARGETS holdem_gui BUNDLE DESTINATION .)
        set(CPACK_GENERATOR "DragNDrop")
        set(CPACK_PACKAGE_NAME "Bot or Fold")
        set(CPACK_PACKAGE_VENDOR "Fallflower")
        set(CPACK_PACKAGE_VERSION "${HOLDEM_VERSION}")
        set(CPACK_PACKAGE_FILE_NAME "Bot-or-Fold-macOS")
        set(CPACK_DMG_VOLUME_NAME "Bot or Fold")
        include(CPack)
    elseif(WIN32)
        install(TARGETS holdem_gui RUNTIME DESTINATION .)
        install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/external/EUI-NEO/assets/"
            DESTINATION assets
            PATTERN "icon.png" EXCLUDE
            PATTERN "icon.ico" EXCLUDE
            PATTERN "icon.svg" EXCLUDE)
        install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/assets/" DESTINATION assets)
        install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/resources/" DESTINATION resources)
    else()
        install(TARGETS holdem_gui RUNTIME DESTINATION bin)
        install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/external/EUI-NEO/assets/"
            DESTINATION bin/assets
            PATTERN "icon.png" EXCLUDE
            PATTERN "icon.ico" EXCLUDE
            PATTERN "icon.svg" EXCLUDE)
        install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/assets/" DESTINATION bin/assets)
        install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/resources/" DESTINATION bin/resources)
    endif()
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(game_api_test tests/game_api_test.cpp)
    target_link_libraries(game_api_test PRIVATE holdem_core)
    target_compile_options(game_api_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME game_api COMMAND game_api_test)

    add_executable(game_controller_test tests/game_controller_test.cpp)
    target_link_libraries(game_controller_test PRIVATE holdem_core)
    target_compile_options(game_controller_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME game_controller COMMAND game_controller_test)

    add_executable(handType_evaluate_test tests/handType_evaluate_test.cpp)
    target_link_libraries(handType_evaluate_test PRIVATE holdem_core)
    target_compile_options(handType_evaluate_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME handType_evaluate COMMAND handType_evaluate_test)

    add_executable(pot_calculator_test tests/pot_calculator_test.cpp)
    target_link_libraries(pot_calculator_test PRIVATE holdem_core)
    target_compile_options(pot_calculator_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME pot_calculator COMMAND pot_calculator_test)

    add_executable(snapshot_redaction_test tests/snapshot_redaction_test.cpp)
    target_link_libraries(snapshot_redaction_test PRIVATE holdem_core)
    target_compile_options(snapshot_redaction_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME snapshot_redaction COMMAND snapshot_redaction_test)

    add_executable(seed_determinism_test tests/seed_determinism_test.cpp)
    target_link_libraries(seed_determinism_test PRIVATE holdem_core)
    target_compile_options(seed_determinism_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME seed_determinism COMMAND seed_determinism_test)

    add_executable(multi_mode_test tests/multi_mode_test.cpp)
    target_link_libraries(multi_mode_test PRIVATE holdem_core)
    target_compile_options(multi_mode_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME multi_mode COMMAND multi_mode_test)

    add_executable(resource_root_test tests/resource_root_test.cpp)
    target_link_libraries(resource_root_test PRIVATE holdem_core)
    target_compile_options(resource_root_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME resource_root COMMAND resource_root_test)

    add_executable(protocol_codec_test tests/protocol_codec_test.cpp)
    target_link_libraries(protocol_codec_test PRIVATE holdem_protocol)
    target_compile_options(protocol_codec_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME protocol_codec COMMAND protocol_codec_test)

    add_executable(frame_codec_test tests/frame_codec_test.cpp)
    target_link_libraries(frame_codec_test PRIVATE holdem_net)
    target_compile_options(frame_codec_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME frame_codec COMMAND frame_codec_test)

    add_executable(memory_transport_test tests/memory_transport_test.cpp)
    target_link_libraries(memory_transport_test PRIVATE holdem_net)
    target_compile_options(memory_transport_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME memory_transport COMMAND memory_transport_test)

    add_executable(protocol_transport_test tests/protocol_transport_test.cpp)
    target_link_libraries(protocol_transport_test PRIVATE
        holdem_protocol holdem_net)
    target_compile_options(protocol_transport_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME protocol_transport COMMAND protocol_transport_test)

    add_executable(bot_overflow_test tests/bot_overflow_test.cpp)
    target_link_libraries(bot_overflow_test PRIVATE holdem_core)
    target_compile_options(bot_overflow_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME bot_overflow COMMAND bot_overflow_test)

    add_executable(baseline_policy_test tests/baseline_policy_test.cpp)
    target_link_libraries(baseline_policy_test PRIVATE holdem_core)
    target_compile_options(baseline_policy_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME baseline_policy COMMAND baseline_policy_test)

    add_executable(postflop_features_test tests/postflop_features_test.cpp)
    target_link_libraries(postflop_features_test PRIVATE holdem_core)
    target_compile_options(postflop_features_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME postflop_features COMMAND postflop_features_test)

    add_executable(range_model_test tests/range_model_test.cpp)
    target_link_libraries(range_model_test PRIVATE holdem_core)
    target_compile_options(range_model_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME range_model COMMAND range_model_test)

    add_executable(opponent_profile_test tests/opponent_profile_test.cpp)
    target_link_libraries(opponent_profile_test PRIVATE holdem_core)
    target_compile_options(opponent_profile_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME opponent_profile COMMAND opponent_profile_test)

    add_executable(bot_selfplay_test tests/bot_selfplay_test.cpp)
    target_link_libraries(bot_selfplay_test PRIVATE holdem_core)
    target_compile_options(bot_selfplay_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME bot_selfplay COMMAND bot_selfplay_test)
    set_tests_properties(bot_selfplay PROPERTIES TIMEOUT 120)

    add_executable(server_limits_test tests/server_limits_test.cpp)
    target_link_libraries(server_limits_test PRIVATE holdem_server_lib)
    target_compile_options(server_limits_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME server_limits COMMAND server_limits_test)
    set_tests_properties(server_limits PROPERTIES TIMEOUT 20)

    add_executable(connection_lifecycle_test tests/connection_lifecycle_test.cpp)
    target_link_libraries(connection_lifecycle_test PRIVATE holdem_server_lib)
    target_compile_options(connection_lifecycle_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME connection_lifecycle COMMAND connection_lifecycle_test)
    set_tests_properties(connection_lifecycle PROPERTIES TIMEOUT 20)

    add_executable(hand_history_test tests/hand_history_test.cpp)
    target_link_libraries(hand_history_test PRIVATE holdem_server_lib)
    target_compile_options(hand_history_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME hand_history COMMAND hand_history_test)

    add_executable(room_rules_test tests/room_rules_test.cpp)
    target_link_libraries(room_rules_test PRIVATE holdem_server_lib)
    target_compile_options(room_rules_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME room_rules COMMAND room_rules_test)

    add_executable(table_flow_test tests/table_flow_test.cpp)
    target_link_libraries(table_flow_test PRIVATE holdem_server_lib)
    target_compile_options(table_flow_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME table_flow COMMAND table_flow_test)

    add_executable(lobby_test tests/lobby_test.cpp)
    target_link_libraries(lobby_test PRIVATE holdem_server_lib)
    target_compile_options(lobby_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME lobby COMMAND lobby_test)

    add_executable(slow_client_test tests/slow_client_test.cpp)
    target_link_libraries(slow_client_test PRIVATE
        holdem_client holdem_server_lib)
    target_compile_options(slow_client_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME slow_client COMMAND slow_client_test)
    set_tests_properties(slow_client PROPERTIES TIMEOUT 40)

    add_executable(multi_room_soak_test tests/multi_room_soak_test.cpp)
    target_link_libraries(multi_room_soak_test PRIVATE
        holdem_client holdem_server_lib)
    target_compile_options(multi_room_soak_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME multi_room_soak COMMAND multi_room_soak_test)
    set_tests_properties(multi_room_soak PROPERTIES TIMEOUT 120)

    add_executable(server_integration_test tests/server_integration_test.cpp)
    target_link_libraries(server_integration_test PRIVATE holdem_server_lib)
    target_compile_options(server_integration_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME server_integration COMMAND server_integration_test)
    set_tests_properties(server_integration PROPERTIES TIMEOUT 40)

    add_executable(remote_session_test tests/remote_session_test.cpp)
    target_link_libraries(remote_session_test PRIVATE holdem_client)
    target_compile_options(remote_session_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME remote_session COMMAND remote_session_test)

    add_executable(table_text_test tests/table_text_test.cpp)
    target_link_libraries(table_text_test PRIVATE holdem_core)
    target_compile_options(table_text_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME table_text COMMAND table_text_test)

    add_executable(tcp_remote_session_test
        tests/tcp_remote_session_test.cpp)
    target_link_libraries(tcp_remote_session_test PRIVATE
        holdem_client holdem_server_lib)
    target_compile_options(tcp_remote_session_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME tcp_remote_session COMMAND tcp_remote_session_test)
    set_tests_properties(tcp_remote_session PROPERTIES TIMEOUT 40)

    add_executable(local_host_test
        tests/local_host_test.cpp
        src/gui/local_host.cpp)
    target_link_libraries(local_host_test PRIVATE
        holdem_client holdem_server_lib)
    target_compile_options(local_host_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME local_host COMMAND local_host_test)
    set_tests_properties(local_host PROPERTIES TIMEOUT 20)

    add_executable(agent_session_test
        tests/agent_session_test.cpp
        src/agent/agent_session.cpp)
    target_link_libraries(agent_session_test PRIVATE
        holdem_client holdem_server_lib)
    target_compile_options(agent_session_test PRIVATE ${HOLDEM_CXX_FLAGS})
    add_test(NAME agent_session COMMAND agent_session_test)
    set_tests_properties(agent_session PROPERTIES TIMEOUT 40)

    set(HOLDEM_TEST_TARGETS
        game_api_test
        game_controller_test
        handType_evaluate_test
        pot_calculator_test
        snapshot_redaction_test
        seed_determinism_test
        multi_mode_test
        resource_root_test
        protocol_codec_test
        frame_codec_test
        memory_transport_test
        protocol_transport_test
        room_rules_test
        hand_history_test
        connection_lifecycle_test
        server_limits_test
        bot_overflow_test
        baseline_policy_test
        postflop_features_test
        range_model_test
        opponent_profile_test
        bot_selfplay_test
        table_flow_test
        lobby_test
        server_integration_test
        multi_room_soak_test
        slow_client_test
        remote_session_test
        table_text_test
        tcp_remote_session_test
        local_host_test
        agent_session_test
    )
    foreach(holdem_test_target IN LISTS HOLDEM_TEST_TARGETS)
        target_compile_options(${holdem_test_target} PRIVATE ${HOLDEM_TEST_FLAGS})
    endforeach()
endif()

# ============================================================================
# Convenience targets
# ============================================================================

if(HOLDEM_BUILD_CLI)
    add_custom_target(run_cli
        COMMAND $<TARGET_FILE:holdem_cli> lhy 9 200 8 1
        DEPENDS holdem_cli
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        USES_TERMINAL
    )
endif()

if(HOLDEM_BUILD_GUI)
    add_custom_target(run_gui
        COMMAND $<TARGET_FILE:holdem_gui>
        DEPENDS holdem_gui
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        USES_TERMINAL
    )

    if(HOLDEM_BUILD_CLI AND HOLDEM_BUILD_SERVER)
        add_custom_target(run_demo
            COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/scripts/run_local_match.sh"
                    --build-dir "${CMAKE_BINARY_DIR}"
            DEPENDS holdem_gui holdem_cli holdem_server
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            USES_TERMINAL
        )
    endif()
endif()
