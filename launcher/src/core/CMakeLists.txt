# The launcher's parts that know no screen (docs/plan-launcher-core.md). They link the kit alone: no SDL, no window, no
# drawing, no family's names. A call that needs one of those stops rekit_launcher_core_tests' link.
add_library(rekit_launcher_core STATIC
  asks.cpp
  banner_hidden.cpp
  catalog.cpp
  controllers.cpp
  counts.cpp
  data_move.cpp
  finder.cpp
  games.cpp
  group.cpp
  installs.cpp
  jobs.cpp
  kept_version.cpp
  locks.cpp
  newest.cpp
  notes.cpp
  own_update.cpp
  came_in.cpp
  played.cpp
  questions.cpp
  runs.cpp
  setting_rows.cpp
  store.cpp
  ../frontend/sdl/launcher_settings.cpp
  ../frontend/sdl/launcher_state.cpp
  ../frontend/sdl/sdl_report.cpp
  ../upgrades/update/release_text.cpp
  ../upgrades/update/whats_new.cpp)
target_include_directories(rekit_launcher_core PUBLIC ..)
find_package(Threads REQUIRED)
target_link_libraries(rekit_launcher_core PUBLIC rekit Threads::Threads)
set_target_properties(rekit_launcher_core PROPERTIES CXX_STANDARD 17 REKIT_LOG_WORD test)
# REKIT_LOG, how each log line of the launcher begins, in all that links this: the family's log_word (rekit_add_launcher), a colon
# and a space. Not for Windows' resource compiler.
target_compile_definitions(rekit_launcher_core PUBLIC "$<$<NOT:$<COMPILE_LANGUAGE:RC>>:REKIT_LOG=\"$<TARGET_PROPERTY:rekit_launcher_core,REKIT_LOG_WORD>: \">")

if(PROJECT_IS_TOP_LEVEL)
  set(kit ${CMAKE_CURRENT_SOURCE_DIR}/../../..)
  set(tests ${kit}/launcher/tests/core)
  add_executable(rekit_launcher_core_tests ${kit}/tests/main.cpp ${tests}/test_core_banner_hidden.cpp ${tests}/test_core_came_in.cpp ${tests}/test_core_catalog.cpp ${tests}/test_core_controllers.cpp ${tests}/test_core_counts.cpp ${tests}/test_core_data_move.cpp ${tests}/test_core_finder.cpp ${tests}/test_core_games.cpp ${tests}/test_core_group.cpp ${tests}/test_core_installs.cpp
                 ${tests}/test_core_jobs.cpp ${tests}/test_core_kept_version.cpp ${tests}/test_core_locks.cpp ${tests}/test_core_log_word.cpp ${tests}/test_core_newest.cpp ${tests}/test_core_notes.cpp ${tests}/test_core_own_update.cpp ${tests}/test_core_questions.cpp ${tests}/test_core_runs.cpp ${tests}/test_core_settings.cpp ${tests}/test_core_store.cpp)
  target_include_directories(rekit_launcher_core_tests PRIVATE ${kit}/tests)
  target_compile_definitions(rekit_launcher_core_tests PRIVATE REKIT_TEST_TMP_ROOT="${CMAKE_BINARY_DIR}" LAUNCHER_SOURCE="${kit}/launcher/src")
  add_executable(rekit_launcher_core_other ${tests}/other_launcher.cpp)  # another launcher, in a process of its own
  target_link_libraries(rekit_launcher_core_other PRIVATE rekit_launcher_core)
  set_target_properties(rekit_launcher_core_other PROPERTIES CXX_STANDARD 17)
  add_dependencies(rekit_launcher_core_tests rekit_launcher_core_other)
  target_compile_definitions(rekit_launcher_core_tests PRIVATE OTHER="$<TARGET_FILE:rekit_launcher_core_other>")
  target_link_libraries(rekit_launcher_core_tests PRIVATE rekit_launcher_core rekit_test_build)
  set_target_properties(rekit_launcher_core_tests PROPERTIES CXX_STANDARD 20)
endif()
