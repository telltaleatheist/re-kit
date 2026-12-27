# rekit_launcher: a family's launcher (docs/plan-family-launcher.md), the module games never link. A family's repo
# builds its launcher with rekit_add_launcher (below): this module, its settings, its art and its built-in catalog.
# The sources are C++17, as they were in mw3-re.
find_package(Freetype REQUIRED)
find_package(SDL3_ttf CONFIG)

# RmlUi (third_party/rmlui, VERSION.txt): the launcher's screens; its fonts by FreeType.
file(GLOB_RECURSE rekit_rmlui_sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/rmlui/Source/Core/*.cpp)
add_library(rekit_rmlui STATIC ${rekit_rmlui_sources})
target_include_directories(rekit_rmlui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/rmlui/Include)
target_compile_definitions(rekit_rmlui PUBLIC RMLUI_STATIC_LIB PRIVATE RMLUI_FONT_ENGINE_FREETYPE RMLUI_VERSION="6.3")
target_compile_options(rekit_rmlui PRIVATE "$<IF:$<CXX_COMPILER_ID:MSVC>,/w,-w>")
target_link_libraries(rekit_rmlui PRIVATE Freetype::Freetype)
set_target_properties(rekit_rmlui PROPERTIES CXX_STANDARD 17)

# The launcher with no screen (docs/plan-launcher-core.md, step 14): class App, a build of its own (src/app).
if(NOT TARGET rekit_launcher_app)
  add_subdirectory(src/app)
endif()

add_library(rekit_launcher STATIC
  src/frontend/sdl/launcher.cpp
  src/frontend/sdl/launcher_ui.cpp
  src/frontend/sdl/settings_buttons.cpp
  src/frontend/sdl/data_folder_start.cpp
  src/frontend/sdl/launcher_pins.cpp
  src/frontend/sdl/file_ask.cpp
  src/frontend/sdl/pad_input.cpp
  src/frontend/sdl/setup_pads.cpp
  src/frontend/sdl/plain_box.cpp
  src/frontend/sdl/launcher_pick_start.cpp
  src/frontend/sdl/crash_report.cpp
  src/frontend/sdl/log_start.cpp
  src/frontend/sdl/sdl_quit.cpp
  src/frontend/sdl/sdl_focus.cpp
  src/frontend/sdl/text_fit.cpp)
target_include_directories(rekit_launcher PUBLIC src)
target_link_libraries(rekit_launcher PUBLIC rekit_rmlui rekit_launcher_app rekit_sdl SDL3::SDL3)
set_target_properties(rekit_launcher PROPERTIES CXX_STANDARD 17)
if(WIN32)
  target_link_libraries(rekit_launcher PUBLIC ole32 uuid shell32)  # launcher_pins' shell links
endif()
if(APPLE)
  target_link_libraries(rekit_launcher PUBLIC "-framework Foundation" "-framework CoreServices")  # sdl_games' Dock and Finder calls; launcher_pick_start's LaunchServices
endif()
# Linux: the lettering's font from the system's when the art has none (launcher.cpp's font_path).
if(UNIX AND NOT APPLE)
  target_sources(rekit_launcher PRIVATE src/frontend/sdl/font_search.cpp)
  target_link_libraries(rekit_launcher PUBLIC SDL3_ttf::SDL3_ttf)
endif()
# On its web-page window (docs/launcher-window.md) in place of today's screens.
if(REKIT_WINDOW)
  target_sources(rekit_launcher PRIVATE src/frontend/sdl/page_launcher.cpp src/frontend/sdl/key_names.cpp src/frontend/sdl/one_window.cpp)
  target_link_libraries(rekit_launcher PUBLIC rekit_window rekit_window_check)
  target_compile_definitions(rekit_launcher PUBLIC REKIT_WINDOW PRIVATE REKIT_WINDOW_CHROMIUM="${REKIT_WINDOW_CHROMIUM}")  # launcher_main.cpp too
endif()
set(REKIT_LAUNCHER_DIR ${CMAKE_CURRENT_SOURCE_DIR} CACHE INTERNAL "the launcher module's folder")

# rekit_add_launcher(<target> FAMILY <family.json> CATALOG <games.json> VERSION <v> [NUMBER <n>] [ASSETS_DIR <dir>] [PAGES_DIR <dir>]
#                    [PACKAGE] [SOURCES <the family's .cpp files>...])
# The family's launcher program: the module's main, built with the family's settings (FAMILY: its names, addresses,
# keys and variable prefix; docs/plan-family-launcher.md, What each family's repo keeps) and its built-in games
# catalog, both built in as text, with the family's own sources (its hooks). VERSION is the program's (--version, the
# update check); ASSETS_DIR its art's folder in a development build (a package carries its art beside the program);
# PAGES_DIR the finished pages, when the build makes them: a package takes its assets/launcher/pages from there;
# PACKAGE a build for players; NUMBER the build's, for Windows (rekit_launcher_version gives both). A repo with
# packaging/packaging.json gets what its package needs with it (package.cmake).
include(${CMAKE_CURRENT_LIST_DIR}/family_source.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/package.cmake)
function(rekit_add_launcher target)
  cmake_parse_arguments(A "PACKAGE" "FAMILY;CATALOG;VERSION;NUMBER;ASSETS_DIR;PAGES_DIR" "SOURCES" ${ARGN})
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${A_FAMILY} ${A_CATALOG})
  file(READ ${A_FAMILY} family)
  string(JSON program GET "${family}" program)
  foreach(key own_folder old_folder root_record settings_file)  # names on the player's disk: one forgotten stops here
    string(JSON name GET "${family}" ${key})
  endforeach()
  string(JSON saves_words GET "${family}" saves_words)  # in the words every uninstall and update shows
  string(JSON report_name GET "${family}" report_name)  # its name in its reports' and counts' addresses (sdl_report.h)
  if(NOT report_name MATCHES "^[a-z0-9-]+$")
    message(FATAL_ERROR "${A_FAMILY}: report_name \"${report_name}\": lowercase letters, digits and - only")
  endif()
  string(JSON log_word GET "${family}" log_word)  # its log lines' first word (src/core/CMakeLists.txt)
  if(NOT log_word MATCHES "^[a-z0-9-]+$")
    message(FATAL_ERROR "${A_FAMILY}: log_word \"${log_word}\": lowercase letters, digits and - only")
  endif()
  set_target_properties(rekit_launcher_core PROPERTIES REKIT_LOG_WORD ${log_word})
  string(JSON sources GET "${family}" sources)
  if(NOT sources MATCHES "\"keys\"[ \t\r\n]*:[ \t\r\n]*\\[[ \t\r\n]*\"[0-9a-fA-F]")
    message(WARNING "${A_FAMILY}: its sources list no signing key: this build takes no fetched catalog (the built-in one only)")
  endif()
  rekit_family_source(${CMAKE_CURRENT_BINARY_DIR}/${target}_family/family_json.cpp ${A_FAMILY} ${A_CATALOG})
  add_library(${target}_family OBJECT ${CMAKE_CURRENT_BINARY_DIR}/${target}_family/family_json.cpp ${A_SOURCES})
  target_link_libraries(${target}_family PUBLIC rekit_launcher)
  set_target_properties(${target}_family PROPERTIES CXX_STANDARD 17)
  add_executable(${target} ${REKIT_LAUNCHER_DIR}/src/frontend/sdl/launcher_main.cpp $<TARGET_OBJECTS:${target}_family>)
  target_link_libraries(${target} PRIVATE rekit_launcher)
  set_target_properties(${target} PROPERTIES CXX_STANDARD 17 OUTPUT_NAME ${program})
  foreach(t ${target} rekit_launcher rekit_launcher_app)
    target_compile_definitions(${t} PRIVATE REKIT_LAUNCHER_VERSION="${A_VERSION}")
    if(A_ASSETS_DIR)
      target_compile_definitions(${t} PRIVATE REKIT_LAUNCHER_ASSETS_DIR="${A_ASSETS_DIR}")
    endif()
  endforeach()
  if(REKIT_WINDOW)
    add_dependencies(${target} rekit_window_files)
    if(NOT A_PACKAGE)
      target_compile_definitions(rekit_launcher PRIVATE REKIT_LAUNCHER_WINDOW_DIR="${REKIT_WINDOW_DIR}")
    endif()
    if(WIN32)
      target_compile_definitions(rekit_window_side PRIVATE REKIT_LAUNCHER_PROGRAM="${program}.exe")  # started by hand it starts this, a folder up
    endif()
    if(APPLE AND NOT A_PACKAGE)  # Chromium wants to be in an app: ${target}_app, a development build's
      set(app ${CMAKE_BINARY_DIR}/${program}.app/Contents)
      file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/${target}_family/Info.plist @ONLY CONTENT [=[<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleExecutable</key><string>@program@</string>
<key>CFBundleIdentifier</key><string>re-kit.development.@program@</string>
<key>CFBundleName</key><string>@program@</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>LSMinimumSystemVersion</key><string>13.0</string>
<key>NSHighResolutionCapable</key><true/>
</dict></plist>
]=])
      add_custom_target(${target}_app DEPENDS ${target} rekit_window_files
        COMMAND ${CMAKE_COMMAND} -E make_directory ${app}/MacOS
        COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:${target}> ${app}/MacOS/
        COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_BINARY_DIR}/${target}_family/Info.plist ${app}/
        COMMAND ${CMAKE_COMMAND} -E rm -rf ${app}/Frameworks
        COMMAND ${REKIT_LAUNCHER_DIR}/src/window/mac/in_app.sh ${REKIT_WINDOW_DIR} ${CMAKE_BINARY_DIR}/${program}.app ${program} VERBATIM)
    endif()
  endif()
  if(A_PACKAGE)
    target_compile_definitions(rekit_launcher PRIVATE REKIT_LAUNCHER_PACKAGE)
    target_compile_definitions(rekit_launcher_app PRIVATE REKIT_LAUNCHER_PACKAGE)
  endif()
  if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/packaging/packaging.json)
    if(NOT A_NUMBER)
      set(A_NUMBER 0)
    endif()
    rekit_launcher_packaging(${target} ${A_FAMILY} "${A_VERSION}" ${A_NUMBER} "${A_PAGES_DIR}")
  elseif(A_PACKAGE)
    message(WARNING "No packaging/packaging.json: this build can't be made into a package (docs/make-a-launcher.md, 13)")
  endif()
endfunction()
