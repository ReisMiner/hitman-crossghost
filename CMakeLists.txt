cmake_minimum_required(VERSION 3.20)

project(CrossGhost LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(GHOST_PUBLIC_ORIGIN "https://hitmanghost.ramon.cc" CACHE STRING
    "Default (EU) CrossGhost server origin: game backend and room service. Players can switch servers in Settings (src/backend/servers.h)")
option(GHOST_DEVELOPMENT_SERVICE_OVERRIDE
    "Allow the GHOST_SERVICE_URL environment variable to override the room service (testing only)" OFF)
set(GHOST_DEPS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party" CACHE PATH
    "ZHMModSDK and DirectX-Headers (scripts/fetch-deps.ps1)")
set(GHOST_LOCALGHOST_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../localghost" CACHE PATH
    "CrossGhost server checkout (crossghost-server), used by the room tunnel integration test")

if(NOT EXISTS "${GHOST_DEPS_DIR}/ZHMModSDK-4.2.1/CMakeLists.txt")
    message(FATAL_ERROR "ZHMModSDK not found in ${GHOST_DEPS_DIR}. Run scripts/fetch-deps.ps1 first.")
endif()

# ZHMModSDK 4.2.1 DevPkg; the game ships the identical SDK runtime.
set(ZHMMODSDK_DIST_DIR "${GHOST_DEPS_DIR}/ZHMModSDK-4.2.1/release" CACHE PATH "" FORCE)
set(ZHMMODSDK_INCLUDE_DIR "${GHOST_DEPS_DIR}/ZHMModSDK-4.2.1/include" CACHE PATH "" FORCE)
add_subdirectory("${GHOST_DEPS_DIR}/ZHMModSDK-4.2.1" "${CMAKE_BINARY_DIR}/zhmdevpkg")

# Networking code shared by the plugin and the tests. No game or SDK dependency.
# The plugin passes the chosen server origin at startup (rooms::SetServerOrigin);
# tests point the room client at a local service.
set(GHOST_NET_SOURCES
    src/net/host_proxy.cpp
    src/net/metadata_fetcher.cpp
    src/net/room_client.cpp
    src/net/udp.cpp)
function(ghost_add_net_library name)
    add_library(${name} STATIC ${GHOST_NET_SOURCES})
    target_include_directories(${name} PUBLIC src)
    target_compile_definitions(${name} PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(${name} PRIVATE /utf-8 /W4)
    target_link_libraries(${name} PUBLIC ws2_32 winhttp bcrypt)
endfunction()

ghost_add_net_library(GhostNet)
target_compile_definitions(GhostNet PRIVATE
    $<$<BOOL:${GHOST_DEVELOPMENT_SERVICE_OVERRIDE}>:GHOST_DEVELOPMENT_SERVICE_OVERRIDE>)

# Game build identification and the offset scanner (src/scan/), shared by the
# plugin, the scan tool and the tests. No game or SDK dependency.
add_library(GhostGameBuild STATIC
    src/game_build.cpp
    src/common/sha256.cpp
    src/scan/pe_image.cpp
    src/scan/scan_epic.cpp
    src/scan/scan_shared.cpp
    src/scan/scan_steam.cpp
    src/scan/scanner.cpp)
target_include_directories(GhostGameBuild PUBLIC src)
target_compile_definitions(GhostGameBuild PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(GhostGameBuild PRIVATE /utf-8 /W4)
target_link_libraries(GhostGameBuild PUBLIC bcrypt version)

# Offline: scans HITMAN3.exe files and prints their kKnownBuilds entries
# (README, "Game updates").
add_executable(CrossGhostScan tools/scan_game_build.cpp)
target_compile_options(CrossGhostScan PRIVATE /utf-8 /W4)
target_link_libraries(CrossGhostScan PRIVATE GhostGameBuild)

add_library(CrossGhost SHARED
    src/plugin_entry.cpp
    src/main_menu.cpp
    src/backend/backend_controller.cpp
    src/backend/backend_patch.cpp
    src/backend/departure.cpp
    src/backend/menu_cache.cpp
    src/backend/online_session.cpp
    src/common/memory.cpp
    src/epic/epic_guest.cpp
    src/epic/epic_plugin.cpp
    src/steam/steam_lobby_shim.cpp
    src/steam/steam_plugin.cpp
    src/ui/room_panel.cpp)
target_include_directories(CrossGhost PRIVATE src "${GHOST_DEPS_DIR}/DirectX-Headers/include")
target_compile_definitions(CrossGhost PRIVATE
    SPDLOG_FMT_EXTERNAL
    GHOST_DEFAULT_ORIGIN="${GHOST_PUBLIC_ORIGIN}")
target_compile_options(CrossGhost PRIVATE /utf-8)
target_link_libraries(CrossGhost PRIVATE
    GhostNet
    GhostGameBuild
    ZHMModSDK
    "${ZHMMODSDK_DIST_DIR}/lib/implot.lib"
    bcrypt
    version)

include(CTest)
if(BUILD_TESTING)
    ghost_add_net_library(GhostNetTesting)

    add_executable(GhostMapTests tests/game_maps_test.cpp)
    target_include_directories(GhostMapTests PRIVATE src)
    add_test(NAME game-maps COMMAND GhostMapTests)

    add_executable(GhostServerSwitchTests tests/server_switch_test.cpp)
    target_include_directories(GhostServerSwitchTests PRIVATE src)
    add_test(NAME server-switch COMMAND GhostServerSwitchTests)

    add_executable(GhostMemoryTests tests/memory_test.cpp src/common/memory.cpp)
    target_include_directories(GhostMemoryTests PRIVATE src)
    add_test(NAME memory COMMAND GhostMemoryTests)

    add_executable(GhostScanTests tests/scan_test.cpp)
    target_link_libraries(GhostScanTests PRIVATE GhostGameBuild)
    add_test(NAME scanner COMMAND GhostScanTests)

    # The scanner against the installed games: every field must match the
    # known-builds table (or, after a game update, the scan must be clean).
    # Only where the games are installed, so not in CI.
    set(GHOST_EPIC_GAME "C:/Program Files/Epic Games/HITMAN3/Retail/HITMAN3.exe" CACHE FILEPATH
        "Epic HITMAN3.exe for the scan-installed-games test")
    set(GHOST_STEAM_GAME "C:/Program Files (x86)/Steam/steamapps/common/HITMAN 3/Retail/HITMAN3.exe" CACHE FILEPATH
        "Steam HITMAN3.exe for the scan-installed-games test")
    set(GHOST_INSTALLED_GAMES)
    foreach(game IN ITEMS "${GHOST_EPIC_GAME}" "${GHOST_STEAM_GAME}")
        if(CMAKE_HOST_WIN32 AND EXISTS "${game}")
            list(APPEND GHOST_INSTALLED_GAMES "${game}")
        endif()
    endforeach()
    if(GHOST_INSTALLED_GAMES)
        add_test(NAME scan-installed-games COMMAND CrossGhostScan --quiet ${GHOST_INSTALLED_GAMES})
        # The same through the Windows loader, as CrossGhost reads it in game.
        add_test(NAME scan-installed-games-loaded COMMAND CrossGhostScan --quiet --loaded ${GHOST_INSTALLED_GAMES})
    else()
        message(STATUS "Skipping the scan-installed-games test (no installed HITMAN3.exe)")
    endif()

    add_executable(GhostRelayTests tests/relay_metadata_test.cpp)
    target_link_libraries(GhostRelayTests PRIVATE GhostNetTesting)
    add_test(NAME relay-metadata COMMAND GhostRelayTests)

    # The installer test invokes pwsh and Windows paths, so it only runs on a
    # Windows build host.
    if(CMAKE_HOST_WIN32)
        add_test(NAME install-script COMMAND pwsh -NoProfile -File
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/install_test.ps1" -Source "$<TARGET_FILE:CrossGhost>")
    endif()

    add_executable(GhostRoomTests tests/room_relay_test.cpp)
    target_link_libraries(GhostRoomTests PRIVATE GhostNetTesting)

    add_executable(GhostMockHost tests/mock_host.cpp)
    target_link_libraries(GhostMockHost PRIVATE GhostNetTesting)

    # The room tunnel test starts a Node server and the cross-built test
    # executable, so it needs a native Windows build host.
    set(ROOM_SERVICE "${GHOST_LOCALGHOST_DIR}/Server/components/ghostRooms/service.mjs")
    if(CMAKE_HOST_WIN32 AND EXISTS "${ROOM_SERVICE}")
        find_program(NODE_EXECUTABLE node REQUIRED)
        add_test(NAME room-tunnel COMMAND "${NODE_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/room_tunnel_test.mjs" "${ROOM_SERVICE}" "$<TARGET_FILE:GhostRoomTests>")
    else()
        message(STATUS "Skipping the room-tunnel test (requires a Windows host and the CrossGhost server checkout)")
    endif()

    # Offline checks of scripts/verify-game-build.py, and that every game
    # address lives in the storefront offset headers.
    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME verify-game-build COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/verify_game_build_test.py")
    else()
        message(STATUS "Skipping the verify-game-build test (requires Python 3)")
    endif()
endif()
