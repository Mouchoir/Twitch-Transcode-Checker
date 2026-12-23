cmake_minimum_required(VERSION 3.28...3.30)

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/common/bootstrap.cmake" NO_POLICY_SCOPE)

project(${_name} VERSION ${_version})
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(ENABLE_FRONTEND_API "Use obs-frontend-api for UI functionality" ON)
option(ENABLE_QT "Use Qt functionality" ON)
option(ENABLE_TESTS "Build the unit tests" OFF)

# The plugin talks to Twitch over WinHTTP and drives the OBS frontend, so it is
# Windows-only by construction. Fail loudly rather than emitting confusing
# compiler errors halfway through a Linux or macOS build.
if(NOT OS_WINDOWS)
  message(FATAL_ERROR "obs-transcode-checker currently supports Windows only (it uses WinHTTP).")
endif()

if(NOT ENABLE_FRONTEND_API OR NOT ENABLE_QT)
  message(
    FATAL_ERROR
    "obs-transcode-checker requires both ENABLE_FRONTEND_API and ENABLE_QT to be ON: "
    "it hooks OBS frontend events and ships a Qt settings dialog."
  )
endif()

include(compilerconfig)
include(defaults)
include(helpers)

add_library(${CMAKE_PROJECT_NAME} MODULE)

find_package(libobs REQUIRED)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::libobs)

# plugin-support.c includes <util/base.h> for blogva, so it needs the libobs
# headers. The template creates this target without any libobs dependency.
if(TARGET plugin-support)
  target_link_libraries(plugin-support PUBLIC OBS::libobs)
endif()

find_package(obs-frontend-api REQUIRED)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::obs-frontend-api)

find_package(Qt6 REQUIRED COMPONENTS Widgets Core)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE Qt6::Core Qt6::Widgets)
set_target_properties(
  ${CMAKE_PROJECT_NAME}
  PROPERTIES AUTOMOC ON AUTOUIC ON AUTORCC ON
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE third_party src)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE winhttp)

target_sources(
  ${CMAKE_PROJECT_NAME}
  PRIVATE
    src/plugin-main.cpp
    src/channel.cpp
    src/channel.hpp
    src/config.cpp
    src/config.hpp
    src/hls_parser.cpp
    src/hls_parser.hpp
    src/http.cpp
    src/http.hpp
    src/settings-dialog.cpp
    src/settings-dialog.hpp
    src/status.cpp
    src/status.hpp
    src/twitch_checker.cpp
    src/twitch_checker.hpp
)

# Without this the linker embeds the absolute path of the build tree into the
# DLL's debug directory, leaking the developer's folder layout to every user who
# downloads a release. %_PDB% keeps just the file name.
if(MSVC)
  target_link_options(${CMAKE_PROJECT_NAME} PRIVATE "/PDBALTPATH:%_PDB%")
endif()

set_target_properties_plugin(${CMAKE_PROJECT_NAME} PROPERTIES OUTPUT_NAME ${_name})

# ---- Tests ----
# The HLS parser is pure logic with no OBS or Windows dependency, so it can be
# exercised by a tiny standalone executable against captured Twitch playlists.
if(ENABLE_TESTS)
  enable_testing()
  add_executable(test_hls_parser tests/test_hls_parser.cpp src/hls_parser.cpp)
  target_include_directories(test_hls_parser PRIVATE src)
  target_compile_definitions(
    test_hls_parser
    PRIVATE TEST_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures"
  )
  set_target_properties(test_hls_parser PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
  add_test(NAME hls_parser COMMAND test_hls_parser "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")

  # Runs the plugin's real Twitch code path outside OBS, against channels that
  # are live right now. It needs the network, so it is built with the tests but
  # deliberately not registered with ctest.
  add_executable(live_probe tests/live_probe.cpp src/twitch_checker.cpp src/http.cpp src/hls_parser.cpp)
  target_include_directories(
    live_probe
    PRIVATE src third_party $<TARGET_PROPERTY:OBS::libobs,INTERFACE_INCLUDE_DIRECTORIES>
  )
  target_link_libraries(live_probe PRIVATE winhttp)
  set_target_properties(live_probe PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
endif()
