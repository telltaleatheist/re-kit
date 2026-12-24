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
  ../frontend/sdl/vulkan_check.cpp)
target_include_directories(rekit_launcher_app PUBLIC ..)
target_link_libraries(rekit_launcher_app PUBLIC rekit_launcher_update rekit_launcher_core rekit_sdl_child SDL3::SDL3)
set_target_properties(rekit_launcher_app PROPERTIES CXX_STANDARD 17)
if(WIN32)
  target_link_libraries(rekit_launcher_app PUBLIC ole32 uuid shell32)
endif()
if(APPLE)
  target_link_libraries(rekit_launcher_app PUBLIC "-framework Foundation" "-framework CoreServices")  # sdl_games' Dock and Finder calls
endif()
