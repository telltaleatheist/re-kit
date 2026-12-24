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

# The catalog's reader, the releases logic, WHAT'S NEW.
add_library(rekit_launcher_update STATIC
  src/upgrades/update/update.cpp
  src/upgrades/update/games.cpp
  src/upgrades/update/whats_new.cpp
  src/upgrades/update/sources.cpp
  src/frontend/sdl/family.cpp
  src/frontend/sdl/run_log.cpp
  src/frontend/sdl/sdl_report.cpp)
target_include_directories(rekit_launcher_update PUBLIC src)
target_link_libraries(rekit_launcher_update PUBLIC rekit SDL3::SDL3)  # the kit's update logic (BT-95); family.cpp's SDL_getenv
set_target_properties(rekit_launcher_update PROPERTIES CXX_STANDARD 17)

add_library(rekit_launcher STATIC
  src/frontend/sdl/launcher.cpp
  src/frontend/sdl/launcher_state.cpp
  src/frontend/sdl/launcher_ui.cpp
  src/frontend/sdl/launcher_own.cpp
  src/frontend/sdl/launcher_job.cpp
  src/frontend/sdl/launcher_settings.cpp
  src/frontend/sdl/settings_list.cpp
  src/frontend/sdl/launcher_folder.cpp
  src/frontend/sdl/launcher_pins.cpp
  src/frontend/sdl/pad_input.cpp
  src/frontend/sdl/plain_box.cpp
  src/frontend/sdl/launcher_pick_start.cpp
  src/frontend/sdl/sdl_update.cpp
  src/frontend/sdl/sdl_games.cpp
  src/frontend/sdl/game_setup.cpp
  src/frontend/sdl/sdl_catalog.cpp
  src/frontend/sdl/crash_report.cpp
  src/frontend/sdl/log_start.cpp
  src/frontend/sdl/sdl_child.cpp
  src/frontend/sdl/sdl_focus.cpp
  src/frontend/sdl/sdl_quit.cpp
  src/frontend/sdl/text_fit.cpp
  src/frontend/sdl/vulkan_check.cpp)
target_include_directories(rekit_launcher PUBLIC src)
target_link_libraries(rekit_launcher PUBLIC rekit_rmlui rekit_launcher_update rekit_sdl SDL3::SDL3)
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
set(REKIT_LAUNCHER_DIR ${CMAKE_CURRENT_SOURCE_DIR} CACHE INTERNAL "the launcher module's folder")

# rekit_add_launcher(<target> FAMILY <family.json> CATALOG <games.json> VERSION <v> [ASSETS_DIR <dir>] [PACKAGE]
#                    [SOURCES <the family's .cpp files>...])
# The family's launcher program: the module's main, built with the family's settings (FAMILY: its names, addresses,
# keys and variable prefix; docs/plan-family-launcher.md, What each family's repo keeps) and its built-in games
# catalog, both built in as text, with the family's own sources (its hooks). VERSION is the program's (--version, the
# update check); ASSETS_DIR its art's folder in a development build (a package carries its art beside the program);
# PACKAGE a build for players.
function(rekit_add_launcher target)
  cmake_parse_arguments(A "PACKAGE" "FAMILY;CATALOG;VERSION;ASSETS_DIR" "SOURCES" ${ARGN})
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
  string(JSON sources GET "${family}" sources)
  file(READ ${A_CATALOG} catalog)
  # One raw literal each: MSVC takes up to 16380 bytes in one.
  foreach(v family sources catalog)
    string(LENGTH "${${v}}" n)
    if(n GREATER 16000 OR "${${v}}" MATCHES "\\)rekit\"")
      message(FATAL_ERROR "rekit_add_launcher: the ${v} text is ${n} bytes, or holds the literal's end: split the literal")
    endif()
  endforeach()
  if(NOT sources MATCHES "\"keys\"[ \t\r\n]*:[ \t\r\n]*\\[[ \t\r\n]*\"[0-9a-fA-F]")
    message(WARNING "${A_FAMILY}: its sources list no signing key: this build takes no fetched catalog (the built-in one only)")
  endif()
  set(gen ${CMAKE_CURRENT_BINARY_DIR}/${target}_family)
  file(CONFIGURE OUTPUT ${gen}/family_json.cpp
       CONTENT "// Written by rekit_add_launcher from ${A_FAMILY}: do not edit.\nnamespace sdlfe::family {\nextern const char kFamilyJson[];\nconst char kFamilyJson[] = R\"rekit(@family@)rekit\";\n}  // namespace sdlfe::family\nnamespace upgrades::update {\nextern const char kBuiltinSources[];\nconst char kBuiltinSources[] = R\"rekit(@sources@)rekit\";\nextern const char kBuiltinCatalog[];\nconst char kBuiltinCatalog[] = R\"rekit(@catalog@)rekit\";\n}  // namespace upgrades::update\n"
       @ONLY)
  add_library(${target}_family OBJECT ${gen}/family_json.cpp ${A_SOURCES})
  target_link_libraries(${target}_family PUBLIC rekit_launcher)
  set_target_properties(${target}_family PROPERTIES CXX_STANDARD 17)
  add_executable(${target} ${REKIT_LAUNCHER_DIR}/src/frontend/sdl/launcher_main.cpp $<TARGET_OBJECTS:${target}_family>)
  target_link_libraries(${target} PRIVATE rekit_launcher)
  set_target_properties(${target} PROPERTIES CXX_STANDARD 17 OUTPUT_NAME ${program})
  foreach(t ${target} rekit_launcher)
    target_compile_definitions(${t} PRIVATE REKIT_LAUNCHER_VERSION="${A_VERSION}")
    if(A_ASSETS_DIR)
      target_compile_definitions(${t} PRIVATE REKIT_LAUNCHER_ASSETS_DIR="${A_ASSETS_DIR}")
    endif()
  endforeach()
  if(A_PACKAGE)
    target_compile_definitions(rekit_launcher PRIVATE REKIT_LAUNCHER_PACKAGE)
  endif()
endfunction()
