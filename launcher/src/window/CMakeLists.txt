# The launcher's web-page window (docs/launcher-window.md).
#   rekit_window         the launcher's side: links no Chromium
#   rekit_window_files   the window itself with Chromium's files, laid out as a package has them, in REKIT_WINDOW_DIR
# CEF_ROOT is an unpacked CEF "minimal" build. Its version is one for all systems (CEF_WANTED).
set(CEF_WANTED "156.0.35+gee5e2fa+chromium-156.0.8078.149")
set(REKIT_WINDOW_CHROMIUM "chromium-156.0.35" CACHE INTERNAL "the folder of the window and Chromium's files, by its version")
set(CEF_ROOT "" CACHE PATH "an unpacked CEF ${CEF_WANTED} minimal build")
option(REKIT_WINDOW_TEST "the window takes a test's lines as well (cef/test_tool.h): never in a package" ${PROJECT_IS_TOP_LEVEL})
if(APPLE)
  enable_language(OBJCXX)
endif()

add_library(rekit_window STATIC actions.cpp lines.cpp window.cpp)
if(APPLE)
  target_sources(rekit_window PRIVATE link_library_mac.mm)
elseif(WIN32)
  target_sources(rekit_window PRIVATE link_program_win.cpp)
else()
  target_sources(rekit_window PRIVATE link_program_posix.cpp)
endif()
target_include_directories(rekit_window PUBLIC .. PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../../src)  # src: json.h
set_target_properties(rekit_window PROPERTIES CXX_STANDARD 20)
find_package(Threads REQUIRED)
target_link_libraries(rekit_window PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
set(THROWS $<$<CXX_COMPILER_ID:MSVC>:/EHsc>)  # find_package(CEF) below empties the flags of all that is built here
target_compile_options(rekit_window PRIVATE ${THROWS})

# --check-pages (check.h) and page-picture: a made-up launcher, from docs/examples.
set(EXAMPLES ${CMAKE_CURRENT_SOURCE_DIR}/../../../docs/examples)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${EXAMPLES}/launcher-state.json ${EXAMPLES}/questions.json)
file(READ ${EXAMPLES}/launcher-state.json state)
file(READ ${EXAMPLES}/questions.json questions)
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/gen/examples.h
     CONTENT "// Written by the build from docs/examples: do not edit.\n#pragma once\ninline constexpr char kMadeUpState[] = R\"rekit(@state@)rekit\";\ninline constexpr char kMadeUpQuestions[] = R\"rekit(@questions@)rekit\";\n" @ONLY)
add_library(rekit_window_check STATIC check.cpp made_up.cpp)
target_include_directories(rekit_window_check PUBLIC .. PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../../src ${CMAKE_CURRENT_BINARY_DIR}/gen)
set_target_properties(rekit_window_check PROPERTIES CXX_STANDARD 20)
target_link_libraries(rekit_window_check PUBLIC rekit_window rekit_launcher_pages)
target_compile_options(rekit_window_check PRIVATE ${THROWS})

if(NOT EXISTS "${CEF_ROOT}/include/cef_version.h")
  message(FATAL_ERROR "REKIT_WINDOW needs -DCEF_ROOT=<an unpacked CEF ${CEF_WANTED} minimal build>")
endif()
file(STRINGS "${CEF_ROOT}/include/cef_version.h" have REGEX "define CEF_VERSION ")
string(FIND "${have}" "\"${CEF_WANTED}\"" same)
if(same EQUAL -1)
  message(FATAL_ERROR "CEF_ROOT holds another CEF than ${CEF_WANTED}: ${have}")
endif()
list(APPEND CMAKE_MODULE_PATH "${CEF_ROOT}/cmake")
find_package(CEF REQUIRED)
add_subdirectory(${CEF_LIBCEF_DLL_WRAPPER_PATH} libcef_dll_wrapper)
if(APPLE)  # a family's build may ask for warnings that CEF's own code has, and CEF makes them errors
  target_compile_options(libcef_dll_wrapper PRIVATE -w)
endif()

# The base's scripts, built in: a page's folder can't lack them or change them.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS base/page.js base/text_only.js base/ask.html base/ask.css base/ask.js)
file(READ base/page.js page)
file(READ base/text_only.js text_only)
file(READ base/ask.html ask_page)
file(READ base/ask.css ask_style)
file(READ base/ask.js ask_script)
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/gen/window_base.h
     CONTENT "// Written by the build from base/: do not edit.\n#pragma once\ninline constexpr char kPageScript[] = R\"rekit(@page@)rekit\";\ninline constexpr char kTextOnlyScript[] = R\"rekit(@text_only@)rekit\";\ninline constexpr char kAskPage[] = R\"rekit(@ask_page@)rekit\";\ninline constexpr char kAskStyle[] = R\"rekit(@ask_style@)rekit\";\ninline constexpr char kAskScript[] = R\"rekit(@ask_script@)rekit\";\n" @ONLY)

# The kit's zip reader and sums, for a package of pages: the window links nothing else of the kit.
set(KIT ${CMAKE_CURRENT_SOURCE_DIR}/../../..)
set(CEF_SIDE actions.cpp lines.cpp ../pages/package.cpp ${KIT}/src/zip.cpp ${KIT}/src/hash.cpp ${KIT}/third_party/miniz/miniz_tinfl.c cef/app.cc cef/host.cc cef/over.cc cef/pages.cc cef/view.cc)
if(REKIT_WINDOW_TEST)
  list(APPEND CEF_SIDE cef/test_tool.cc)
else()
  list(APPEND CEF_SIDE cef/no_test_tool.cc)
endif()
function(cef_side t)
  add_dependencies(${t} libcef_dll_wrapper)
  target_include_directories(${t} PRIVATE .. ${KIT}/src ${KIT}/include ${KIT}/third_party ${CMAKE_CURRENT_BINARY_DIR}/gen)
  target_link_libraries(${t} PRIVATE libcef_dll_wrapper ${CEF_STANDARD_LIBS})
  if(REKIT_WINDOW_TEST)
    target_compile_definitions(${t} PRIVATE REKIT_WINDOW_TEST)
  endif()
endfunction()

set(REKIT_WINDOW_DIR ${CMAKE_CURRENT_BINARY_DIR}/files CACHE INTERNAL "the window and Chromium, as a package has them")
set(HERE ${CMAKE_CURRENT_SOURCE_DIR})
set(NAME "launcher-window")
if(APPLE)
  add_library(rekit_window_side SHARED ${CEF_SIDE} cef/library_mac.mm)
  set_target_properties(rekit_window_side PROPERTIES OUTPUT_NAME ${NAME} PREFIX "" CXX_VISIBILITY_PRESET hidden)
  add_executable(rekit_window_helper ${CEF_SIDE} cef/helper_mac.cc)
  foreach(t rekit_window_side rekit_window_helper)
    SET_LIBRARY_TARGET_PROPERTIES(${t})
    cef_side(${t})
    target_compile_options(${t} PRIVATE -Wno-deprecated-declarations -Wno-gnu-zero-variadic-macro-arguments -Wno-error)
  endforeach()
  target_compile_options(rekit_window_side PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
  add_custom_target(rekit_window_files ALL DEPENDS rekit_window_side rekit_window_helper
    COMMAND ${HERE}/mac/frameworks.sh ${REKIT_WINDOW_DIR} "${CEF_BINARY_DIR_RELEASE}/Chromium Embedded Framework.framework" $<TARGET_FILE:rekit_window_side> $<TARGET_FILE:rekit_window_helper>
    VERBATIM)
else()
  set(TO ${REKIT_WINDOW_DIR}/${REKIT_WINDOW_CHROMIUM})
  ADD_LOGICAL_TARGET(libcef_lib "${CEF_LIB_DEBUG}" "${CEF_LIB_RELEASE}")
  if(WIN32)
    set(FILES libcef.dll chrome_elf.dll d3dcompiler_47.dll v8_context_snapshot.bin)
    add_library(rekit_window_side SHARED ${CEF_SIDE} cef/start_win.cc)
    set_target_properties(rekit_window_side PROPERTIES OUTPUT_NAME ${NAME})
    SET_LIBRARY_TARGET_PROPERTIES(rekit_window_side)
    cef_side(rekit_window_side)
    target_link_libraries(rekit_window_side PRIVATE libcef_lib shell32 bcrypt)
    target_compile_options(rekit_window_side PRIVATE /WX- /wd4100 /wd4244 /wd4267 /wd4996)
    set(START COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CEF_BINARY_DIR_RELEASE}/bootstrap.exe ${TO}/${NAME}.exe)
    set(STRIP_IT)
  else()
    set(FILES libcef.so v8_context_snapshot.bin)
    add_executable(rekit_window_side ${CEF_SIDE} cef/start_linux.cc cef/sandbox_linux.cc)
    set_target_properties(rekit_window_side PROPERTIES OUTPUT_NAME ${NAME})
    SET_EXECUTABLE_TARGET_PROPERTIES(rekit_window_side)
    cef_side(rekit_window_side)
    target_link_libraries(rekit_window_side PRIVATE libcef_lib)
    target_compile_options(rekit_window_side PRIVATE -Wno-error -frtti)
    target_link_options(rekit_window_side PRIVATE -static-libstdc++ -static-libgcc "-Wl,-rpath,$ORIGIN")
    set(START)
    set(STRIP_IT COMMAND ${CMAKE_STRIP} ${TO}/libcef.so ${TO}/${NAME})
  endif()
  set(COPY COMMAND ${CMAKE_COMMAND} -E make_directory ${TO}/locales
           COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CEF_RESOURCE_DIR}/locales/en-US.pak ${TO}/locales/)
  foreach(f ${FILES})
    list(APPEND COPY COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CEF_BINARY_DIR_RELEASE}/${f} ${TO}/)
  endforeach()
  foreach(f chrome_100_percent.pak chrome_200_percent.pak icudtl.dat resources.pak)
    list(APPEND COPY COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CEF_RESOURCE_DIR}/${f} ${TO}/)
  endforeach()
  add_custom_target(rekit_window_files ALL DEPENDS rekit_window_side ${COPY} ${START} COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:rekit_window_side> ${TO}/ ${STRIP_IT} VERBATIM)
endif()

# The target page-picture: ${CMAKE_BINARY_DIR}/page-picture, a folder that works on any computer of the same system.
if(PROJECT_IS_TOP_LEVEL AND REKIT_WINDOW_TEST)
  set(P ${HERE}/../../../tools/page_picture)
  add_executable(rekit_page_picture ${P}/main.cpp)
  target_include_directories(rekit_page_picture PRIVATE .. ${HERE}/../../../src)
  target_link_libraries(rekit_page_picture PRIVATE rekit_window_check)
  target_compile_options(rekit_page_picture PRIVATE ${THROWS})
  target_compile_definitions(rekit_page_picture PRIVATE REKIT_WINDOW_CHROMIUM="${REKIT_WINDOW_CHROMIUM}")
  set(OUT ${CMAKE_BINARY_DIR}/page-picture)
  if(APPLE)
    set(APP ${OUT}/page-picture.app/Contents)
    set(LAY_OUT COMMAND ${CMAKE_COMMAND} -E make_directory ${APP}/MacOS
                COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:rekit_page_picture> ${APP}/MacOS/page-picture
                COMMAND ${CMAKE_COMMAND} -E copy ${P}/Info.plist ${APP}/Info.plist
                COMMAND ${CMAKE_COMMAND} -E copy ${P}/page-picture.sh ${OUT}/page-picture
                COMMAND ${CMAKE_COMMAND} -E rm -rf ${APP}/Frameworks
                COMMAND ditto ${REKIT_WINDOW_DIR} ${APP}/Frameworks)
  else()
    set(LAY_OUT COMMAND ${CMAKE_COMMAND} -E make_directory ${OUT}
                COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:rekit_page_picture> ${OUT}/page-picture$<TARGET_FILE_SUFFIX:rekit_page_picture>
                COMMAND ${CMAKE_COMMAND} -E copy_directory ${REKIT_WINDOW_DIR}/${REKIT_WINDOW_CHROMIUM} ${OUT}/${REKIT_WINDOW_CHROMIUM})
  endif()
  add_custom_target(page-picture DEPENDS rekit_page_picture rekit_window_files ${LAY_OUT} VERBATIM)
endif()

if(PROJECT_IS_TOP_LEVEL AND REKIT_WINDOW_TEST)
  set(T ${HERE}/../../../tests)
  add_executable(rekit_window_tests ${T}/window/main.cpp ${T}/window/test_window.cpp ${T}/window/window_support.cpp ${HERE}/../frontend/sdl/launcher_state.cpp)
  target_include_directories(rekit_window_tests PRIVATE ${T} .. ${HERE}/../../../src)
  target_link_libraries(rekit_window_tests PRIVATE rekit_window_check rekit_window rekit)
  target_compile_options(rekit_window_tests PRIVATE ${THROWS})
  if(WIN32)
    target_link_libraries(rekit_window_tests PRIVATE ws2_32)
  endif()
  target_compile_definitions(rekit_window_tests PRIVATE REKIT_SOURCE_DIR="${HERE}/../../.." REKIT_TEST_TMP_ROOT="${CMAKE_BINARY_DIR}" REKIT_WINDOW_DIR="${REKIT_WINDOW_DIR}" REKIT_WINDOW_CHROMIUM="${REKIT_WINDOW_CHROMIUM}" REKIT_PAGE_PICTURE="${CMAKE_BINARY_DIR}/page-picture")
  if(TARGET rekit_sdl)  # controllers, and the box for a launcher without its window
    target_sources(rekit_window_tests PRIVATE ${T}/window/test_window_sdl.cpp ${HERE}/../frontend/sdl/pad_input.cpp ${HERE}/../frontend/sdl/plain_box.cpp)
    target_link_libraries(rekit_window_tests PRIVATE rekit_sdl)
  endif()
  add_dependencies(rekit_window_tests rekit_window_files page-picture)
  if(APPLE)  # Chromium wants to be in an app: the tests are one
    set(APP ${CMAKE_BINARY_DIR}/rekit_window_tests.app/Contents)
    set_target_properties(rekit_window_tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${APP}/MacOS)
    add_custom_target(rekit_window_tests_app ALL DEPENDS rekit_window_tests rekit_window_files  # each time: either may be new
      COMMAND ${CMAKE_COMMAND} -E copy ${T}/window/Info.plist ${APP}/Info.plist
      COMMAND ${CMAKE_COMMAND} -E rm -rf ${APP}/Frameworks
      COMMAND ditto ${REKIT_WINDOW_DIR} ${APP}/Frameworks VERBATIM)
  endif()
endif()
