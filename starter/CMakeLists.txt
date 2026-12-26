# A launcher of your own on the shared base (re-kit). Copy this folder and change it: docs/make-a-launcher.md.
#   python3 extern/re-kit/tools/window/new_chromium.py get cef && cmake -S . -B build -G Ninja && cmake --build build
cmake_minimum_required(VERSION 3.20)
if(NOT CMAKE_BUILD_TYPE)  # before project(): on Windows that makes it Debug, and the small CEF has Release only
  set(CMAKE_BUILD_TYPE Release CACHE STRING "")
endif()
project(example_launcher LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# The base: a git submodule in extern/re-kit. Inside the base itself, the folder above.
set(kit ${CMAKE_CURRENT_SOURCE_DIR}/extern/re-kit)
if(NOT EXISTS ${kit}/launcher/CMakeLists.txt AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../launcher/CMakeLists.txt)
  set(kit ${CMAKE_CURRENT_SOURCE_DIR}/..)
endif()
if(NOT EXISTS ${kit}/launcher/CMakeLists.txt)
  message(FATAL_ERROR "extern/re-kit is empty: git submodule update --init")
endif()

set(CEF_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/cef CACHE PATH "Chromium, as new_chromium.py get unpacked it")
set(LAUNCHER_VERSION "" CACHE STRING "this launcher's version; empty: the newest vX.Y.Z tag in its git repo")
option(LAUNCHER_PACKAGE "for players: the files beside the program, no path of this computer in it" OFF)

find_package(SDL3 CONFIG REQUIRED)
set(REKIT_LAUNCHER ON CACHE BOOL "" FORCE)
set(REKIT_WINDOW ON CACHE BOOL "" FORCE)
set(REKIT_FAMILY_THEME ${CMAKE_CURRENT_SOURCE_DIR}/theme.json CACHE FILEPATH "" FORCE)
add_subdirectory(${kit} re-kit EXCLUDE_FROM_ALL)

set(art ASSETS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/assets)
if(LAUNCHER_PACKAGE)
  set(art PACKAGE)
  set(package PACKAGE)
endif()
set(version ${LAUNCHER_VERSION})
set(number 0)
if(NOT version AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/.git)
  rekit_launcher_version(version number ${package})
elseif(NOT version)
  set(version v0.1.0)
endif()
rekit_add_launcher(launcher FAMILY ${CMAKE_CURRENT_SOURCE_DIR}/family.json CATALOG ${CMAKE_CURRENT_SOURCE_DIR}/catalog/games.json
                   VERSION ${version} NUMBER ${number} ${art} SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src/family.cpp)
if(TARGET launcher_app)  # the Mac: Chromium runs only in an app
  add_custom_target(app ALL DEPENDS launcher_app)
endif()
