# The launcher with no screen, and what it stands on: no RmlUi, no Chromium, no rekit_sdl. SDL is its clock, its processes
# and its files; it opens no window.
# The catalog's reader, the releases logic, WHAT'S NEW.
add_library(rekit_launcher_update STATIC
  ../upgrades/update/update.cpp
  ../upgrades/update/games.cpp
  ../upgrades/update/sources.cpp
  ../frontend/sdl/family.cpp
  ../frontend/sdl/run_log.cpp)
target_include_directories(rekit_launcher_update PUBLIC ..)
target_link_libraries(rekit_launcher_update PUBLIC rekit rekit_launcher_core SDL3::SDL3)  # the kit's update logic (BT-95); family.cpp's SDL_getenv
set_target_properties(rekit_launcher_update PROPERTIES CXX_STANDARD 17)

add_library(rekit_launcher_app STATIC
  actions.cpp
  app.cpp
  app_files.cpp
  app_games.cpp
  app_install.cpp
  app_play.cpp
  state.cpp
  ../frontend/sdl/file_work.cpp
  ../frontend/sdl/game_setup.cpp
  ../frontend/sdl/launcher_folder.cpp
  ../frontend/sdl/launcher_job.cpp
  ../frontend/sdl/launcher_own.cpp
  ../frontend/sdl/sdl_catalog.cpp
  ../frontend/sdl/sdl_child.cpp
  ../frontend/sdl/sdl_games.cpp
  ../frontend/sdl/sdl_update.cpp
  ../frontend/sdl/settings_list.cpp
  ../frontend/sdl/small_update.cpp
  ../frontend/sdl/vulkan_check.cpp
  ../window/actions.cpp   # the table a page is held to: one for both sides
  ../window/lines.cpp)
target_include_directories(rekit_launcher_app PUBLIC .. PRIVATE ../../../src)  # window/actions.cpp's json.h
target_link_libraries(rekit_launcher_app PUBLIC rekit_launcher_update rekit_launcher_pages rekit_launcher_core rekit_sdl_child SDL3::SDL3)
set_target_properties(rekit_launcher_app PROPERTIES CXX_STANDARD 17)
if(WIN32)
  target_link_libraries(rekit_launcher_app PUBLIC ole32 uuid shell32)
endif()
if(APPLE)
  target_link_libraries(rekit_launcher_app PUBLIC "-framework Foundation" "-framework CoreServices")  # sdl_games' Dock and Finder calls
endif()

if(PROJECT_IS_TOP_LEVEL)  # every action by name, on this library alone (launcher/tests/app)
  set(kit ${CMAKE_CURRENT_SOURCE_DIR}/../../..)
  set(tests ${kit}/launcher/tests/app)
  include(${kit}/launcher/family_source.cmake)
  rekit_family_source(${CMAKE_CURRENT_BINARY_DIR}/test_family.cpp ${tests}/family.json ${tests}/games.json)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${tests}/family.json ${tests}/games.json)
  # Two stand-in games: an older path's program carries its version (program_version), a kit's says it.
  add_executable(rekit_launcher_app_stand ${tests}/stand.cpp)
  add_executable(rekit_launcher_app_stand_old ${tests}/stand.cpp)
  target_compile_definitions(rekit_launcher_app_stand_old PRIVATE STAMP="MW3-PROGRAM-VERSION:v1.0.0")
  set_target_properties(rekit_launcher_app_stand rekit_launcher_app_stand_old PROPERTIES CXX_STANDARD 17)
  add_executable(rekit_launcher_app_tests ${kit}/tests/main.cpp ${tests}/family.cpp ${tests}/test_app_actions.cpp ${tests}/test_small_update.cpp ${CMAKE_CURRENT_BINARY_DIR}/test_family.cpp)
  target_include_directories(rekit_launcher_app_tests PRIVATE ${kit}/tests ${kit}/src)
  target_compile_definitions(rekit_launcher_app_tests PRIVATE REKIT_TEST_TMP_ROOT="${CMAKE_BINARY_DIR}" STAND="$<TARGET_FILE:rekit_launcher_app_stand>" STAND_OLD="$<TARGET_FILE:rekit_launcher_app_stand_old>"
                             ACTIONS="${kit}/launcher/src/window/actions.cpp")
  target_link_libraries(rekit_launcher_app_tests PRIVATE rekit_launcher_app rekit_test_build)
  set_target_properties(rekit_launcher_app_tests PROPERTIES CXX_STANDARD 20)
  target_compile_definitions(rekit_launcher_app PRIVATE REKIT_LAUNCHER_VERSION="0.1.0")  # a launcher gives its own
  add_dependencies(rekit_launcher_app_tests rekit_launcher_app_stand rekit_launcher_app_stand_old)
endif()
