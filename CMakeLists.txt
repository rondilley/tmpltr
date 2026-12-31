# Native Windows build of libtmpltr and the graphical program. All other systems
# use ./bootstrap and ./configure.
cmake_minimum_required(VERSION 3.20)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

# the release number is only in m4/version.m4
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS m4/version.m4)
file(READ m4/version.m4 version)
string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" version "${version}")

project(tmpltr VERSION ${version} LANGUAGES C)
if(NOT WIN32)
  message(FATAL_ERROR "Use ./bootstrap and ./configure on this system")
endif()

set(CMAKE_C_STANDARD 11)
# one file that also starts on a computer without the Visual C++ runtime
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(MSVC)
  add_compile_options(/W4 /utf-8 /guard:cf)
  add_link_options(/guard:cf)
else()
  add_compile_options(-Wall -Wextra)
  add_link_options(-static)
endif()
add_compile_definitions(_CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)

add_library(libtmpltr STATIC
  src/libtmpltr.c src/tmpltr.c src/parser.c src/parser_interface.c src/match.c src/io.c
  src/mem.c src/hash.c src/char_class.c src/string_intern.c src/win32.c)
target_compile_definitions(libtmpltr PRIVATE TMPLTR_BUILD VERSION="${PROJECT_VERSION}"
  HAVE_FCNTL_H=1 HAVE_INTTYPES_H=1 HAVE_STDINT_H=1 HAVE_STRING_H=1)
target_link_libraries(libtmpltr PUBLIC bcrypt)
set_target_properties(libtmpltr PROPERTIES OUTPUT_NAME tmpltr)
if(MSVC)
  # parameters that are not used have a GCC attribute, and the sizes that become
  # smaller have a limit in the code
  target_compile_options(libtmpltr PRIVATE /wd4100 /wd4244 /wd4267)
endif()

add_library(model STATIC gui/core/model.c gui/core/model.h)
target_link_libraries(model PUBLIC libtmpltr)

enable_testing()
add_executable(check_model gui/core/check_model.c)
target_link_libraries(check_model PRIVATE model)
add_test(NAME check_model COMMAND check_model)

# the library test uses pthread, which Visual Studio does not have
if(MINGW)
  add_executable(check_libtmpltr src/check_libtmpltr.c)
  target_link_libraries(check_libtmpltr PRIVATE libtmpltr pthread)
  add_test(NAME check_libtmpltr COMMAND check_libtmpltr)
endif()

enable_language(RC)
add_executable(tmpltr-gui WIN32 gui/win32/main.c gui/win32/resource.h gui/win32/app.rc)
configure_file(gui/win32/version.h.in version.h @ONLY)
target_include_directories(tmpltr-gui PRIVATE "${CMAKE_BINARY_DIR}")
target_compile_definitions(tmpltr-gui PRIVATE UNICODE _UNICODE _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_link_libraries(tmpltr-gui PRIVATE model comctl32 comdlg32 ole32 shell32 uxtheme)
set_property(SOURCE gui/win32/app.rc APPEND PROPERTY OBJECT_DEPENDS
  "${CMAKE_SOURCE_DIR}/gui/win32/app.manifest;${CMAKE_SOURCE_DIR}/gui/win32/app.ico")
# app.rc has the manifest
if(MSVC)
  target_link_options(tmpltr-gui PRIVATE /MANIFEST:NO)
else()
  target_link_options(tmpltr-gui PRIVATE -municode)
  target_compile_options(tmpltr-gui PRIVATE $<$<COMPILE_LANGUAGE:C>:-Wno-missing-field-initializers>)
endif()
