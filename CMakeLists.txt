cmake_minimum_required(VERSION 3.20)
project(re_setup_kit C CXX)

# Built on its own (its tests) or inside a game (add_subdirectory): target rekit.
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# The kit in modules (DESIGN.md, "Modules"). rekit_usage carries what every part compiles and links with; the core's
# sources and each module's are compiled once, as object libraries, and gathered into the archives games link:
#   rekit           the whole kit: the core and every module (disc images, CD audio, cabinets), registered by itself.
#   rekit_core      the core alone; a game links the modules it uses beside it and registers them at start:
#   rekit_disc      disc images and cue sheets as sources (rekit/disc_images.h: register_disc_images)
#   rekit_cdaudio   a cue's audio tracks written as music files (rekit/cue_audio.h: write_cue_audio; rekit/cue_stream.h: from an archive)
#   rekit_cabinets  InstallShield cabinets (rekit/installshield.h)
#   rekit_3ds       a 3DS dump as a source (rekit/ds_dump.h: register_ds_dump)
# A game links rekit or rekit_core, never both; a module it doesn't link isn't in its program.
add_library(rekit_usage INTERFACE)
target_include_directories(rekit_usage INTERFACE include third_party)  # third_party: miniz's inflate (tinfl), public for a game that inflates too.
add_library(rekit_objs OBJECT
  src/archive.cpp
  src/backup.cpp
  src/catalog.cpp
  src/code_page.cpp
  src/controls.cpp
  src/controls_file.cpp
  src/data_folder.cpp
  src/family.cpp
  src/family_folder.cpp
  src/family_root.cpp
  src/files.cpp
  src/game_folder.cpp
  src/game_location.cpp
  src/shared_original.cpp
  src/needs.cpp
  src/old_install.cpp
  src/own_file.cpp
  src/portable.cpp
  src/hash.cpp
  src/manifest.cpp
  src/original.cpp
  src/player_files.cpp
  src/program_record.cpp
  src/places.cpp src/search.cpp
  src/settings.cpp
  src/sign.cpp
  src/sources.cpp
  src/status.cpp
  src/folder_update.cpp
  src/update.cpp
  src/zip.cpp
  third_party/miniz/miniz_tinfl.c
  third_party/monocypher/monocypher.c
  third_party/monocypher/monocypher-ed25519.c
)
add_library(rekit_disc_objs OBJECT src/cue.cpp src/cue_sound.cpp src/disc.cpp src/disc_source.cpp src/nrg.cpp)
add_library(rekit_cdaudio_objs OBJECT src/cue_audio.cpp src/cue_stream.cpp)
add_library(rekit_cabinets_objs OBJECT src/installshield.cpp)
# BT-143: the kit's user agent names its commit (re-setup-kit/<commit>); "unknown" outside a git checkout.
execute_process(COMMAND git -C "${CMAKE_CURRENT_SOURCE_DIR}" rev-parse --short=7 HEAD OUTPUT_VARIABLE REKIT_COMMIT
                OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT REKIT_COMMIT)
  set(REKIT_COMMIT unknown)
endif()
set_property(SOURCE src/update.cpp APPEND PROPERTY COMPILE_DEFINITIONS REKIT_KIT_VERSION="${REKIT_COMMIT}")
find_package(Threads REQUIRED)  # the search reads each place on a thread of its own
target_link_libraries(rekit_usage INTERFACE Threads::Threads)
foreach(o rekit_objs rekit_disc_objs rekit_cdaudio_objs rekit_cabinets_objs)
  target_link_libraries(${o} PUBLIC rekit_usage)
  # Position-independent: a game may link the kit into a shared library (mech3-pm-re's libpmprobe.so; GNU ld refuses
  # a non-PIC static archive there, found by MW1's first Linux build 2026-11-23).
  set_target_properties(${o} PROPERTIES POSITION_INDEPENDENT_CODE ON)
endforeach()
add_library(rekit STATIC src/modules_all.cpp $<TARGET_OBJECTS:rekit_objs> $<TARGET_OBJECTS:rekit_disc_objs>
            $<TARGET_OBJECTS:rekit_cdaudio_objs> $<TARGET_OBJECTS:rekit_cabinets_objs>)
add_library(rekit_core STATIC src/modules_none.cpp $<TARGET_OBJECTS:rekit_objs>)
add_library(rekit_disc STATIC $<TARGET_OBJECTS:rekit_disc_objs>)
target_link_libraries(rekit_disc PUBLIC rekit_core)
add_library(rekit_cdaudio STATIC $<TARGET_OBJECTS:rekit_cdaudio_objs>)
target_link_libraries(rekit_cdaudio PUBLIC rekit_disc)
add_library(rekit_cabinets STATIC $<TARGET_OBJECTS:rekit_cabinets_objs>)
target_link_libraries(rekit_cabinets PUBLIC rekit_core)
# The 3DS module: a player's decrypted 3DS dump as a source (rekit/ds_dump.h). Only a game that links it and calls
# rekit::ds::register_ds_dump carries any 3DS reading; it is not in rekit.
add_library(rekit_3ds STATIC src/ds_dump.cpp)
target_link_libraries(rekit_3ds PUBLIC rekit_core)
foreach(l rekit rekit_core)
  target_link_libraries(${l} PUBLIC rekit_usage)
  target_include_directories(${l} PRIVATE src)
endforeach()
foreach(l rekit rekit_core rekit_disc rekit_cdaudio rekit_cabinets rekit_3ds)
  set_target_properties(${l} PROPERTIES POSITION_INDEPENDENT_CODE ON)
endforeach()

# Test programs link this as well (never a shipped one): /Applications becomes REKIT_APPLICATIONS (rekit/test_build.h).
add_library(rekit_test_build OBJECT src/test_build.cpp)
target_compile_definitions(rekit_test_build PUBLIC REKIT_TEST_BUILD)
target_link_libraries(rekit_test_build PUBLIC rekit_usage)
if(WIN32)
  target_link_libraries(rekit_usage INTERFACE advapi32 shell32 ole32 bcrypt)  # the install search reads the registry; user_data_base; SHA-256
endif()
set_source_files_properties(third_party/miniz/miniz_tinfl.c third_party/monocypher/monocypher.c third_party/monocypher/monocypher-ed25519.c PROPERTIES COMPILE_OPTIONS "$<IF:$<C_COMPILER_ID:MSVC>,/w,-w>")

# libarchive (zip, 7z, RAR, tar, ISO 9660) with zlib and liblzma. A game may
# point REKIT_LIBARCHIVE_INCLUDE/_LIB at its own build; else the usual places.
# Without it, setup reads folders, drives, .iso and .cue only.
if(NOT REKIT_LIBARCHIVE_INCLUDE)
  find_path(REKIT_LIBARCHIVE_INCLUDE archive.h
            HINTS /opt/homebrew/opt/libarchive/include /usr/local/opt/libarchive/include)
endif()
if(NOT REKIT_LIBARCHIVE_LIB)
  find_library(REKIT_LIBARCHIVE_LIB NAMES archive archive_static
               HINTS /opt/homebrew/opt/libarchive/lib /usr/local/opt/libarchive/lib)
endif()
if(REKIT_LIBARCHIVE_INCLUDE AND REKIT_LIBARCHIVE_LIB)
  target_include_directories(rekit_usage INTERFACE "${REKIT_LIBARCHIVE_INCLUDE}")
  target_link_libraries(rekit_usage INTERFACE "${REKIT_LIBARCHIVE_LIB}")
  if(REKIT_LIBARCHIVE_LIB MATCHES "\\.(a|lib)$")
    target_compile_definitions(rekit_usage INTERFACE LIBARCHIVE_STATIC)
    # A static libarchive needs its zlib and liblzma linked after it (GNU ld reads the line in order; a game's own
    # copies earlier on the line do not count): those beside it first, else the system's.
    get_filename_component(REKIT_LIBARCHIVE_DIR "${REKIT_LIBARCHIVE_LIB}" DIRECTORY)
    find_library(REKIT_LZMA_LIB NAMES lzma liblzma HINTS "${REKIT_LIBARCHIVE_DIR}")
    find_library(REKIT_Z_LIB NAMES z zlibstatic zlib zs HINTS "${REKIT_LIBARCHIVE_DIR}")
    foreach(dep REKIT_LZMA_LIB REKIT_Z_LIB)
      if(${dep})
        target_link_libraries(rekit_usage INTERFACE "${${dep}}")
      endif()
    endforeach()
  endif()
  target_compile_definitions(rekit_usage INTERFACE REKIT_HAVE_LIBARCHIVE=1)
  message(STATUS "rekit: libarchive ${REKIT_LIBARCHIVE_LIB}")
else()
  target_compile_definitions(rekit_usage INTERFACE REKIT_HAVE_LIBARCHIVE=0)
  message(STATUS "rekit: no libarchive (folders, drives, .iso and .cue only)")
endif()

option(REKIT_LAUNCHER "build the launcher module (a family's launcher)" OFF)  # below
# The SDL layer (pickers, helper programs, the setup screen): rekit_sdl, when SDL3 is there.
if(NOT TARGET SDL3::SDL3)
  find_package(SDL3 CONFIG QUIET)
endif()
if(TARGET SDL3::SDL3)
  # The setup screen draws its text with stb_truetype and reads PNG art with stb_image (third_party/stb). Its look is
  # the family's theme file (BT-85): its colours, fonts and sounds built in, only that family's. A launcher names its own:
  # the default is BattleTech's, for that family's games. A font or a sound it leaves out: the system's font, no sound.
  if(REKIT_LAUNCHER AND NOT PROJECT_IS_TOP_LEVEL AND NOT DEFINED REKIT_FAMILY_THEME)
    message(FATAL_ERROR "Set REKIT_FAMILY_THEME to your launcher's own theme file before add_subdirectory (docs/make-a-launcher.md)")
  endif()
  set(REKIT_FAMILY_THEME "${CMAKE_CURRENT_SOURCE_DIR}/assets/battletech-theme.json" CACHE FILEPATH "the family's theme file (DESIGN.md, The rule)")
  include(cmake/embed_assets.cmake)
  file(READ "${REKIT_FAMILY_THEME}" theme_json)
  get_filename_component(theme_dir "${REKIT_FAMILY_THEME}" DIRECTORY)
  foreach(k font font_body click hover)
    string(JSON theme_${k} ERROR_VARIABLE none GET "${theme_json}" ${k})
    if(none)
      set(theme_${k} "-")
    else()
      string(PREPEND theme_${k} "${theme_dir}/")
    endif()
  endforeach()
  set(REKIT_ASSETS_CPP "${CMAKE_CURRENT_BINARY_DIR}/rekit_assets.cpp")
  rekit_embed_assets("${REKIT_ASSETS_CPP}"
    kit_theme_json "${REKIT_FAMILY_THEME}"
    kit_font_bold "${theme_font}"
    kit_font_body "${theme_font_body}"
    kit_click_wav "${theme_click}"
    kit_hover_wav "${theme_hover}")
  set(theme_notices "")
  string(JSON n_notices ERROR_VARIABLE none LENGTH "${theme_json}" notices)
  if(n_notices GREATER 0)
    math(EXPR last_notice "${n_notices} - 1")
    foreach(i RANGE 0 ${last_notice})
      string(JSON f GET "${theme_json}" notices ${i})
      list(APPEND theme_notices "${theme_dir}/${f}")
    endforeach()
  endif()
  # rekit_sdl over the whole kit (rekit), rekit_sdl_core over rekit_core: the same objects.
  # Its programs started and stopped (rekit/sdl/child.h) are a library of their own: the launcher's part with no screen
  # needs those and nothing else of it.
  add_library(rekit_sdl_child STATIC src/sdl/child.cpp)
  target_link_libraries(rekit_sdl_child PUBLIC rekit_usage SDL3::SDL3)
  set_target_properties(rekit_sdl_child PROPERTIES POSITION_INDEPENDENT_CODE ON)
  add_library(rekit_sdl_objs OBJECT src/sdl/configure.cpp src/sdl/controls_input.cpp src/sdl/file_list.cpp src/sdl/game_menu.cpp src/sdl/setup_ops.cpp src/sdl/setup_original.cpp src/sdl/setup_screen.cpp src/sdl/setup_serve.cpp src/sdl/setup_text.cpp src/sdl/theme.cpp src/sdl/update.cpp src/sdl/update_serve.cpp src/sdl/uninstall_serve.cpp "${REKIT_ASSETS_CPP}")
  target_include_directories(rekit_sdl_objs PRIVATE src/sdl)
  target_link_libraries(rekit_sdl_objs PUBLIC rekit_usage SDL3::SDL3)
  set_target_properties(rekit_sdl_objs PROPERTIES POSITION_INDEPENDENT_CODE ON)
  add_library(rekit_sdl STATIC $<TARGET_OBJECTS:rekit_sdl_objs>)
  add_library(rekit_sdl_core STATIC $<TARGET_OBJECTS:rekit_sdl_objs>)
  target_link_libraries(rekit_sdl_core PUBLIC rekit_sdl_child rekit_core SDL3::SDL3)
  set_target_properties(rekit_sdl_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
  # What a game's package must ship beside its program for rekit_sdl: the built-in fonts' licence (OFL). A game's
  # packaging copies every file in this list, so all games ship the same notices (THIRD-PARTY.md).
  set(REKIT_NOTICE_FILES "${theme_notices}" CACHE INTERNAL "files a package with rekit_sdl ships")
  target_link_libraries(rekit_sdl PUBLIC rekit_sdl_child rekit SDL3::SDL3)
  set_target_properties(rekit_sdl PROPERTIES POSITION_INDEPENDENT_CODE ON)
  message(STATUS "rekit: SDL layer (rekit_sdl)")
endif()

if(PROJECT_IS_TOP_LEVEL)
  add_executable(rekit_tests tests/main.cpp tests/test_archive.cpp tests/test_cue_audio.cpp tests/test_cabinets.cpp tests/test_files.cpp tests/test_family_folder.cpp tests/test_game_folder.cpp tests/test_game_location.cpp tests/test_shared_original.cpp tests/test_needs.cpp tests/test_sources.cpp tests/test_search.cpp tests/test_status.cpp tests/test_backup.cpp tests/test_update.cpp tests/test_folder_update.cpp tests/test_names.cpp tests/test_nrg.cpp tests/test_original.cpp tests/test_sign.cpp tests/test_zip.cpp tests/test_catalog_pages.cpp tests/test_catalog_banner.cpp tests/test_catalog_for_pages.cpp tests/test_sign_notarize.cpp tests/test_data_folder.cpp tests/test_program_record.cpp tests/test_settings.cpp tests/test_slow_watch.cpp tests/test_code_page.cpp tests/test_old_install.cpp tests/test_portable.cpp tests/test_ds_dump.cpp tests/test_own_home.cpp tests/test_modules.cpp tests/test_controls.cpp tests/test_check.cpp)
  target_include_directories(rekit_tests PRIVATE tests)
  target_compile_definitions(rekit_tests PRIVATE REKIT_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_sources(rekit_tests PRIVATE tests/test_manifest.cpp)  # the install record (CHECK MY FILES)
  target_link_libraries(rekit_tests PRIVATE rekit rekit_3ds rekit_test_build)
  target_compile_definitions(rekit_tests PRIVATE REKIT_TEST_TMP_ROOT="${CMAKE_BINARY_DIR}")
  # The core alone, with the one module its test registers (tests/test_modules_core.cpp).
  add_executable(rekit_core_tests tests/main.cpp tests/test_modules_core.cpp)
  target_include_directories(rekit_core_tests PRIVATE tests src)
  target_compile_definitions(rekit_core_tests PRIVATE REKIT_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}" REKIT_TEST_TMP_ROOT="${CMAKE_BINARY_DIR}")
  target_link_libraries(rekit_core_tests PRIVATE rekit_disc rekit_core rekit_test_build)
  # The core with no module at all: a link check, never run.
  add_executable(rekit_core_alone tests/core_alone.cpp)
  target_link_libraries(rekit_core_alone PRIVATE rekit_core)
  if(TARGET rekit_sdl)
    target_sources(rekit_tests PRIVATE tests/test_sdl.cpp tests/test_file_list.cpp tests/test_own_file.cpp tests/test_unpacked.cpp tests/test_game_menu.cpp tests/test_setup_screen.cpp tests/test_setup_serve.cpp tests/test_update_sdl.cpp tests/test_update_menu.cpp tests/test_counts.cpp tests/test_player_files.cpp)
    target_link_libraries(rekit_tests PRIVATE rekit_sdl)
    if(WIN32)
      target_link_libraries(rekit_tests PRIVATE ws2_32)  # test_counts.cpp's stand-in server (count_server.h)
    endif()
  endif()
  # On Windows the DLLs it links (SDL3.dll) copied beside rekit_tests.exe, so it starts from its own folder with no
  # PATH set up first. None to copy (a static SDL, no SDL layer): nothing is run.
  if(WIN32 AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.21)
    add_custom_command(TARGET rekit_tests POST_BUILD
      COMMAND "$<$<BOOL:$<TARGET_RUNTIME_DLLS:rekit_tests>>:${CMAKE_COMMAND};-E;copy_if_different;$<TARGET_RUNTIME_DLLS:rekit_tests>;$<TARGET_FILE_DIR:rekit_tests>>"
      COMMAND_EXPAND_LISTS)
  endif()
endif()

# The update engine's demo game for real-system runs (tools/update_demo): v1.2.0, v1.4.0 and v1.6.0, signed with
# the test keys only. Off unless asked for.
option(REKIT_UPDATE_DEMO "build the update demo game" OFF)
if(REKIT_UPDATE_DEMO AND TARGET rekit_sdl)
  foreach(v 1.2.0 1.4.0 1.6.0)
    string(REPLACE "." "_" n ${v})
    add_executable(rekit_update_demo_${n} tools/update_demo/main.cpp)
    target_include_directories(rekit_update_demo_${n} PRIVATE tests)
    target_compile_definitions(rekit_update_demo_${n} PRIVATE REKIT_DEMO_TAG="v${v}")
    target_link_libraries(rekit_update_demo_${n} PRIVATE rekit_sdl)
    if(WIN32)  # the games' UTF-8 code page, so its paths are read as the games read theirs
      target_sources(rekit_update_demo_${n} PRIVATE tools/update_demo/utf8.manifest)
    endif()
  endforeach()
endif()

# A family's launcher (launcher/CMakeLists.txt, docs/plan-family-launcher.md): rekit_launcher and rekit_add_launcher,
# for a family's repo that builds its launcher. Games never build it. Its parts that know no screen, and their tests,
# need nothing but the kit (launcher/src/core).
if(REKIT_LAUNCHER OR PROJECT_IS_TOP_LEVEL)
  add_subdirectory(launcher/src/core)
  add_subdirectory(launcher/src/pages)
endif()
if(PROJECT_IS_TOP_LEVEL AND TARGET rekit_sdl)
  add_subdirectory(launcher/src/app)  # the launcher with no screen, alone: its tests link nothing that could draw
endif()
# The launcher's web-page window (launcher/src/window, docs/launcher-window.md). It needs an unpacked CEF (CEF_ROOT).
option(REKIT_WINDOW "build the launcher's web-page window" OFF)
if(REKIT_WINDOW)
  add_subdirectory(launcher/src/window)
endif()

if(REKIT_LAUNCHER)
  if(NOT TARGET rekit_sdl)
    message(FATAL_ERROR "REKIT_LAUNCHER needs SDL3 (rekit_sdl)")
  endif()
  add_subdirectory(launcher)
endif()
