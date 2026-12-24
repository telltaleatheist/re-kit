# The launcher's pages updated on their own (docs/plan-launcher-pages.md, section 3): no SDL, no Chromium.
add_library(rekit_launcher_pages STATIC keeper.cpp package.cpp)
target_include_directories(rekit_launcher_pages PUBLIC .. PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../../src)  # src: json.h
target_link_libraries(rekit_launcher_pages PUBLIC rekit_launcher_core)
set_target_properties(rekit_launcher_pages PROPERTIES CXX_STANDARD 20)

if(PROJECT_IS_TOP_LEVEL)
  set(kit ${CMAKE_CURRENT_SOURCE_DIR}/../../..)
  add_executable(rekit_launcher_pages_tests ${kit}/tests/main.cpp ${kit}/launcher/tests/pages/test_pages_package.cpp ${kit}/launcher/tests/pages/test_pages_keeper.cpp)
  target_include_directories(rekit_launcher_pages_tests PRIVATE ${kit}/tests)
  target_compile_definitions(rekit_launcher_pages_tests PRIVATE REKIT_TEST_TMP_ROOT="${CMAKE_BINARY_DIR}")
  target_link_libraries(rekit_launcher_pages_tests PRIVATE rekit_launcher_pages rekit_test_build)
  set_target_properties(rekit_launcher_pages_tests PROPERTIES CXX_STANDARD 20)
endif()
