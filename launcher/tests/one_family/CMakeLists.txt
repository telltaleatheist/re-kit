# A made-up family with one game, its launcher built and run as a test (BT-177): nothing of another family's in its
# names, folders or words. A project of its own, since the launcher module is built for one family a build folder:
#   cmake -S launcher/tests/one_family -B <build> -G Ninja [-DREKIT_FAMILY_ASSETS=<dir>] && cmake --build <build>
#   <build>/one_family_tests   (REKIT_TEST=<names> for some of them)
cmake_minimum_required(VERSION 3.20)
project(rekit_one_family C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(SDL3 CONFIG REQUIRED)
set(kit ${CMAKE_CURRENT_SOURCE_DIR}/../../..)
set(REKIT_LAUNCHER ON CACHE BOOL "" FORCE)
add_subdirectory(${kit} re-kit EXCLUDE_FROM_ALL)

# The screens' documents and art are a family's (assets/launcher/ui): those of the repo this kit is a submodule of.
set(REKIT_FAMILY_ASSETS ${kit}/../../assets CACHE PATH "a family's assets folder, for the screens' documents")
get_filename_component(assets ${REKIT_FAMILY_ASSETS} ABSOLUTE)
if(NOT EXISTS ${assets}/launcher/ui/launcher.rml)
  message(FATAL_ERROR "no launcher/ui/launcher.rml in ${assets}: name a family's assets with -DREKIT_FAMILY_ASSETS")
endif()

rekit_add_launcher(zephyr FAMILY ${CMAKE_CURRENT_SOURCE_DIR}/family.json CATALOG ${CMAKE_CURRENT_SOURCE_DIR}/games.json
                   VERSION v0.1.0 ASSETS_DIR ${assets} SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/family.cpp)
# The same, built from a family.json without one key the build doesn't look at: the program itself has to say so.
file(READ family.json forgot)
string(JSON forgot REMOVE "${forgot}" window_title)
string(JSON forgot SET "${forgot}" program "\"zephyr_forgot\"")
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/forgot.json CONTENT "@forgot@" @ONLY)
rekit_add_launcher(zephyr_forgot FAMILY ${CMAKE_CURRENT_BINARY_DIR}/forgot.json CATALOG ${CMAKE_CURRENT_SOURCE_DIR}/games.json
                   VERSION v0.1.0 ASSETS_DIR ${assets} SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/family.cpp)
add_executable(kite kite.cpp)
if(MSVC)  # as a family's own: no console
  target_link_options(zephyr PRIVATE /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup)
endif()

add_executable(one_family_tests ${kit}/tests/main.cpp test_one_family.cpp test_find_screen.cpp $<TARGET_OBJECTS:zephyr_family>)
target_include_directories(one_family_tests PRIVATE ${kit}/tests)
target_compile_definitions(one_family_tests PRIVATE REKIT_TEST_TMP_ROOT="${CMAKE_BINARY_DIR}" ZEPHYR="$<TARGET_FILE:zephyr>"
                           ZEPHYR_FORGOT="$<TARGET_FILE:zephyr_forgot>" KITE="$<TARGET_FILE:kite>" ASSETS="${assets}" CATALOG="${CMAKE_CURRENT_SOURCE_DIR}/games.json")
target_link_libraries(one_family_tests PRIVATE rekit rekit_test_build rekit_launcher)
set_target_properties(one_family_tests PROPERTIES CXX_STANDARD 20)
add_dependencies(one_family_tests zephyr zephyr_forgot kite)

if(NOT WIN32)  # every run watched for reads and writes out of bounds: all of the launcher or none, they share containers
  foreach(t rekit_launcher_core rekit_launcher_update rekit_launcher_app rekit_launcher zephyr zephyr_forgot)
    target_compile_options(${t} PRIVATE -fsanitize=address)
  endforeach()
  target_link_options(zephyr PRIVATE -fsanitize=address)
  target_link_options(zephyr_forgot PRIVATE -fsanitize=address)
  target_link_options(one_family_tests PRIVATE -fsanitize=address)
endif()
