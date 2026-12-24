cmake_minimum_required(VERSION 3.20)
project(Hyperbolic VERSION 0.1.2 LANGUAGES C CXX)
set(GBARECOMP_GAME_VERSION "${PROJECT_VERSION}" CACHE STRING "Player-visible build version" FORCE)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(GBARECOMP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/gbarecomp"
    CACHE PATH "Path to Hyperbolic's gbarecomp checkout")
if(NOT EXISTS "${GBARECOMP_ROOT}/CMakeLists.txt")
    message(FATAL_ERROR "GBARECOMP_ROOT is not a gbarecomp checkout: ${GBARECOMP_ROOT}\n"
                        "Run: git submodule update --init --recursive")
endif()

set(RECOMP_UI_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/recomp-ui"
    CACHE PATH "Path to the shared recomp-ui checkout")
set(GBARECOMP_RUNTIME_UI_ROOT "${RECOMP_UI_ROOT}"
    CACHE PATH "recomp-ui root used by the live GBA runtime overlay")
set(GBARECOMP_ENABLE_MODS ON CACHE BOOL "Enable the mod catalog (cheats, view features)" FORCE)
set(GBARECOMP_EMBED_SRC_DIR OFF CACHE BOOL "Keep the build machine path out of Hyperbolic.exe" FORCE)
# Graphics > Upscaling: the engine's HQ2x/HQ3x/HQ4x, from the hqx library
# (LGPL-2.1+), built as a separate, replaceable gbarecomp-hqx.dll and shipped
# with its source (gbarecomp/third_party/hqx).
set(GBARECOMP_ENABLE_HQ2X ON CACHE BOOL "" FORCE)

# Game modules (gbarecomp/docs/GAME_MODULES.md): Hyperbolic.exe carries no code
# made from any ROM. Each game's code is recompiled from the player's own ROM
# and compiled into its own module (native/<game>-cart.dll) on their machine,
# with the game kit (build/gamekit). There is no build that links a game in:
# the three games are separate modules, loaded one per process.
set(GBARECOMP_GAME_MODULE ON CACHE BOOL "" FORCE)

# macOS: no runtime self-heal compiler. The games' code is fully static, and on
# a Mac without Xcode's tools the `c++` it would run is Apple's stub, which pops
# the "install developer tools" dialog. A miss still runs on the interpreter
# bridge and is reported (GBARECOMP_SELFHEAL_RECOMPILE=1 turns healing back on).
if(APPLE)
    set(GBARECOMP_SELFHEAL_RECOMPILE_DEFAULT OFF CACHE BOOL "" FORCE)
endif()

add_subdirectory("${GBARECOMP_ROOT}" gbarecomp_build EXCLUDE_FROM_ALL)

add_executable(Hyperbolic
    src/main.cpp
    src/games.cpp
    src/picker.cpp
    src/launch_checks.cpp
    src/game_build.cpp
    src/build_screen.cpp
    src/boxart.cpp
    src/macos_bundle.cpp
    src/games/webfoot_audio.cpp
    # Game-side view code from mstan's ports (PolyForm Noncommercial; see
    # THIRD_PARTY_NOTICES.md). It reads the running game; none of it is made
    # from a ROM.
    src/games/buu/buus_fury_extended_view.cpp
    src/games/buu/buus_fury_adaptive_view_plugin.cpp
    src/games/log2/legacy2_extended_view.cpp
    src/games/log2/legacy2_adaptive_view_plugin.cpp
    src/games/log/legacy_extended_view.cpp
    src/games/log/legacy_adaptive_view_plugin.cpp)

# The recompiler players run: one file, no compiler runtime DLLs beside it.
if(MINGW)
    target_link_options(gba_recompile PRIVATE -static)
elseif(UNIX AND NOT APPLE)
    # Apple has no static libc++/libgcc; the system libc++ is always there.
    target_link_options(gba_recompile PRIVATE -static-libstdc++ -static-libgcc)
endif()

# Hyperbolic hands it the ROM's and the folders' paths as UTF-8, so it needs the
# same UTF-8 code page as Hyperbolic itself, or a folder named in another script
# than Windows' own language can't be opened.
if(WIN32)
    enable_language(RC)
    file(TO_CMAKE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/recomp-ui/windows/recomp_utf8.manifest" HYPERBOLIC_UTF8_MANIFEST)
    file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/utf8_manifest.rc"
         CONTENT "1 24 \"@HYPERBOLIC_UTF8_MANIFEST@\"\n" @ONLY)
    target_sources(gba_recompile PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/utf8_manifest.rc")
endif()

# The game kit next to the program (tools/make_gamekit.py): the recompiler, the
# module SDK and the compiler (tools/zig_toolchain.py).
if(WIN32)
    set(HYPERBOLIC_ZIG_PLATFORM windows)
elseif(APPLE)
    set(HYPERBOLIC_ZIG_PLATFORM macos)
else()
    set(HYPERBOLIC_ZIG_PLATFORM linux)
endif()
set(HYPERBOLIC_ZIG_DIR "${CMAKE_CURRENT_SOURCE_DIR}/tools/toolchain-cache/zig-${HYPERBOLIC_ZIG_PLATFORM}"
    CACHE PATH "Trimmed Zig for the game kit (python tools/zig_toolchain.py)")
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_custom_target(hyperbolic_gamekit ALL
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/make_gamekit.py"
        --dest "$<TARGET_FILE_DIR:Hyperbolic>/gamekit"
        --recompiler "$<TARGET_FILE:gba_recompile>"
        --zig "${HYPERBOLIC_ZIG_DIR}"
    DEPENDS gba_recompile
    COMMENT "Assembling the game kit"
    VERBATIM)
add_dependencies(hyperbolic_gamekit Hyperbolic)

target_include_directories(Hyperbolic PRIVATE
    "${GBARECOMP_ROOT}/src/armv4t"
    "${GBARECOMP_ROOT}/src/gba"
    "${GBARECOMP_ROOT}/src/runtime"
    "${GBARECOMP_ROOT}/src/debug"
    src)

if(MSVC)
    target_link_libraries(Hyperbolic PRIVATE
        gbarecomp_runtime gbarecomp_debug gbarecomp_gba gbarecomp_armv4t)
    target_link_options(Hyperbolic PRIVATE /STACK:16777216)
elseif(APPLE)
    # ld64 resolves symbols across static archives without --start-group.
    target_link_libraries(Hyperbolic PRIVATE
        gbarecomp_runtime gbarecomp_debug gbarecomp_gba gbarecomp_armv4t)
    # 16 MiB main-thread stack, matching the Windows /STACK reserve.
    target_link_options(Hyperbolic PRIVATE -Wl,-stack_size,0x1000000)
else()
    target_link_libraries(Hyperbolic PRIVATE
        "-Wl,--start-group"
        gbarecomp_runtime gbarecomp_debug gbarecomp_gba gbarecomp_armv4t
        "-Wl,--end-group")
    if(WIN32)
        target_link_options(Hyperbolic PRIVATE -Wl,--stack,16777216)
    endif()
endif()

target_compile_definitions(Hyperbolic PRIVATE
    GBARECOMP_GAME_VERSION="${GBARECOMP_GAME_VERSION}"
    GBARECOMP_DEFAULT_DEBUG_PORT=19930
    GBARECOMP_WINDOW_TITLE="Hyperbolic"
    GBARECOMP_DEFAULT_GAME_CONFIG="games/buu/game.toml"
    GBARECOMP_ENABLE_MODS=1)
if(TARGET gbarecomp_hqx)
    target_compile_definitions(Hyperbolic PRIVATE HYPERBOLIC_HQX=1)
    gbarecomp_stage_hq2x(Hyperbolic)   # gbarecomp-hqx.dll and its source, next to the program
endif()

# recomp-ui: each game's launcher page (ROM, settings, controls, mods) and the
# in-game menu. The picker and the build window draw with its Dear ImGui.
option(GBAGAME_RECOMP_UI "Build the recomp-ui launcher and overlay" ON)
if(GBAGAME_RECOMP_UI)
    include(${RECOMP_UI_ROOT}/recomp_ui.cmake)
    add_library(game_launcher_ui STATIC src/game_launcher_boot.cpp)
    target_include_directories(game_launcher_ui PRIVATE
        "${GBARECOMP_ROOT}/src/runtime"
        "${GBARECOMP_ROOT}/src/gba"
        src)
    target_compile_definitions(game_launcher_ui PRIVATE GBARECOMP_ENABLE_MODS=1)
    recomp_target_launcher_ui(game_launcher_ui CONSOLE gba)
    find_package(SDL2 REQUIRED)
    target_link_libraries(game_launcher_ui PUBLIC SDL2::SDL2)
    if(WIN32)
        target_link_libraries(game_launcher_ui PUBLIC opengl32)
    endif()
    target_link_libraries(Hyperbolic PRIVATE game_launcher_ui)
    target_compile_definitions(Hyperbolic PRIVATE GBAGAME_RECOMP_UI)
    target_include_directories(Hyperbolic PRIVATE "${RECOMP_UI_ROOT}/src/third_party/imgui")
endif()

# Each game's config (function map from mstan's port) next to the program.
add_custom_command(TARGET Hyperbolic POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/games" "$<TARGET_FILE_DIR:Hyperbolic>/games"
    COMMENT "Staging the game configs")
file(GLOB_RECURSE HYPERBOLIC_GAME_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/games/*")
set_property(TARGET Hyperbolic APPEND PROPERTY LINK_DEPENDS ${HYPERBOLIC_GAME_FILES})

# Preloaded mod catalog (cheats and view features, off by default).
set(HYPERBOLIC_PRELOADED_MODS "${CMAKE_CURRENT_SOURCE_DIR}/mods/preloaded")
if(EXISTS "${HYPERBOLIC_PRELOADED_MODS}/packages")
    file(GLOB_RECURSE HYPERBOLIC_MOD_MANIFESTS CONFIGURE_DEPENDS
        "${HYPERBOLIC_PRELOADED_MODS}/packages/*.toml")
    set_property(TARGET Hyperbolic APPEND PROPERTY LINK_DEPENDS ${HYPERBOLIC_MOD_MANIFESTS})
    add_custom_command(TARGET Hyperbolic POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${HYPERBOLIC_PRELOADED_MODS}" "$<TARGET_FILE_DIR:Hyperbolic>/mods"
        COMMENT "Staging the preloaded mod catalog")
endif()

# Hyperbolic's own icon (original art, art/icon/make_icon.py), and the UTF-8 code
# page (Windows 10 1903 or newer). recomp-ui adds that manifest to programs only,
# and here it gets a library (game_launcher_ui). Without it a folder named with an
# umlaut or an accent ends a game at its start (tests/windows_paths.ps1).
if(WIN32)
    enable_language(RC)
    target_sources(Hyperbolic PRIVATE src/hyperbolic.rc
        "${CMAKE_CURRENT_BINARY_DIR}/utf8_manifest.rc")
    set_property(SOURCE src/hyperbolic.rc APPEND PROPERTY OBJECT_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/art/icon/hyperbolic.ico")
endif()
add_custom_command(TARGET Hyperbolic POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:Hyperbolic>/assets/img"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/art/icon/hyperbolic.ico" "$<TARGET_FILE_DIR:Hyperbolic>/assets/img/icon.ico"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/art/icon/hyperbolic_256.png" "$<TARGET_FILE_DIR:Hyperbolic>/assets/img/icon.png"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/art/icon/brand_game.tga" "$<TARGET_FILE_DIR:Hyperbolic>/assets/img/brand_game.tga"
    # The shared launcher library stages a photograph of a Game Boy Advance
    # (with its wordmark) for the Controls page and a console maker's logo mark
    # as its default emblem. Hyperbolic ships neither: its own drawing replaces
    # the photograph (art/pad/make_pad.py) and its own mark is the emblem.
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/art/pad/pad_gba.tga" "$<TARGET_FILE_DIR:Hyperbolic>/assets/img/pad_gba.tga"
    COMMAND ${CMAKE_COMMAND} -E rm -f "$<TARGET_FILE_DIR:Hyperbolic>/assets/img/brand_mark.tga"
    COMMENT "Staging the Hyperbolic icon and art")

# Menu fonts, under the names the menus look for, with their licences: Kanit for text and
# Bangers for titles. They ship as files beside the program (nothing comes from the system),
# so the same names work on Linux; keep the case exact.
set(HYPERBOLIC_FONTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/fonts")
add_custom_command(TARGET Hyperbolic POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:Hyperbolic>/assets/fonts/licenses"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${HYPERBOLIC_FONTS}/Kanit/Kanit-Regular.ttf" "$<TARGET_FILE_DIR:Hyperbolic>/assets/fonts/ui_body.ttf"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${HYPERBOLIC_FONTS}/Kanit/Kanit-SemiBold.ttf" "$<TARGET_FILE_DIR:Hyperbolic>/assets/fonts/ui_bold.ttf"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${HYPERBOLIC_FONTS}/Bangers/Bangers-Regular.ttf" "$<TARGET_FILE_DIR:Hyperbolic>/assets/fonts/ui_title.ttf"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${HYPERBOLIC_FONTS}/Kanit/OFL.txt" "$<TARGET_FILE_DIR:Hyperbolic>/assets/fonts/licenses/Kanit-OFL.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${HYPERBOLIC_FONTS}/Bangers/OFL.txt" "$<TARGET_FILE_DIR:Hyperbolic>/assets/fonts/licenses/Bangers-OFL.txt"
    COMMAND ${CMAKE_COMMAND} -E rm -f "$<TARGET_FILE_DIR:Hyperbolic>/assets/fonts/licenses/Fredoka-OFL.txt"
    COMMENT "Staging the menu fonts")

# How the on-PC build copes when the compiler is refused (tests/game_build_test.cpp): ctest -R game_build.
option(HYPERBOLIC_BUILD_TESTS "Build Hyperbolic's own tests" OFF)
if(HYPERBOLIC_BUILD_TESTS)
    enable_testing()
    find_package(Threads REQUIRED)
    add_executable(game_build_test tests/game_build_test.cpp src/game_build.cpp)
    target_include_directories(game_build_test PRIVATE src)
    target_link_libraries(game_build_test PRIVATE Threads::Threads)
    add_test(NAME game_build COMMAND game_build_test)
endif()

# Runtime DLLs for a double-clickable build (MinGW + SDL2).
if(MINGW)
    get_filename_component(HYPERBOLIC_MINGW_BIN "${CMAKE_CXX_COMPILER}" DIRECTORY)
    foreach(dll SDL2.dll libstdc++-6.dll libgcc_s_seh-1.dll libwinpthread-1.dll)
        if(EXISTS "${HYPERBOLIC_MINGW_BIN}/${dll}")
            add_custom_command(TARGET Hyperbolic POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${HYPERBOLIC_MINGW_BIN}/${dll}" "$<TARGET_FILE_DIR:Hyperbolic>")
        endif()
    endforeach()
endif()
