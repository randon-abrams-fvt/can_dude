cmake_minimum_required(VERSION 3.24)
project(can_dude VERSION 0.1.0 LANGUAGES CXX)

include(CTest)
set(FETCHCONTENT_UPDATES_DISCONNECTED ON CACHE BOOL "Use pinned dependencies without update checks")
include(FetchContent)
option(CAN_DUDE_BUILD_GUI "Build the Windows desktop application" ${WIN32})
option(CAN_DUDE_CHECK_UI "Compile platform-independent UI on non-Windows hosts" OFF)
set(CAN_DUDE_SAMPLE_DBC "" CACHE FILEPATH "Optional external DBC for a load test")

# DBC only: do not fetch/build XML, command-line tools, or upstream tests.
set(build_kcd OFF CACHE BOOL "" FORCE)
set(build_tools OFF CACHE BOOL "" FORCE)
set(build_tests OFF CACHE BOOL "" FORCE)
set(build_examples OFF CACHE BOOL "" FORCE)
FetchContent_Declare(dbcppp
    GIT_REPOSITORY https://github.com/xR3b0rn/dbcppp.git
    GIT_TAG b520607559223ac02a7ca87d47b4932cd9f3d21b
    GIT_SUBMODULES "")
FetchContent_MakeAvailable(dbcppp)
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/licenses")
configure_file("${dbcppp_SOURCE_DIR}/LICENSE"
    "${CMAKE_BINARY_DIR}/licenses/dbcppp.txt" COPYONLY)
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/licenses/boost.txt"
    "${CMAKE_BINARY_DIR}/licenses/boost.txt" COPYONLY)
if(WIN32)
    target_compile_definitions(dbcppp PRIVATE DBCPPP_EXPORT)
    set_target_properties(dbcppp PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
endif()

add_library(can_dude_core
    src/config/config.cpp
    src/dbc/database.cpp
    src/runtime/session.cpp
    src/runtime/loopback.cpp
    src/runtime/transport.cpp
    src/runtime/pcan_transport.cpp
    src/runtime/engine.cpp)
if(WIN32)
    # Developer-machine fallback only. The SDK DLL is never copied into the build output.
    set(CAN_DUDE_PCAN_DEV_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../resources/pcan_basic/x64"
        CACHE PATH "Fallback folder searched for PCANBasic.dll; empty disables it")
    target_sources(can_dude_core PRIVATE src/platform/pcan_api_windows.cpp)
    target_compile_definitions(can_dude_core PRIVATE
        CAN_DUDE_PCAN_DEV_DIR="${CAN_DUDE_PCAN_DEV_DIR}")
endif()
find_package(Threads REQUIRED)
target_include_directories(can_dude_core PUBLIC include)
target_compile_features(can_dude_core PUBLIC cxx_std_20)
target_link_libraries(can_dude_core PRIVATE dbcppp Threads::Threads)
if(MSVC)
    target_compile_options(can_dude_core PRIVATE /W4 /permissive-)
else()
    target_compile_options(can_dude_core PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

add_executable(can_dude_inspect src/inspect.cpp)
target_link_libraries(can_dude_inspect PRIVATE can_dude_core)

if(BUILD_TESTING)
    add_executable(can_dude_tests tests/core_tests.cpp)
    target_link_libraries(can_dude_tests PRIVATE can_dude_core)
    target_compile_definitions(can_dude_tests PRIVATE
        FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
    add_test(NAME core COMMAND can_dude_tests)
    if(CAN_DUDE_SAMPLE_DBC)
        add_test(NAME sample_dbc COMMAND can_dude_inspect "${CAN_DUDE_SAMPLE_DBC}")
    endif()
endif()

if(CAN_DUDE_BUILD_GUI AND NOT WIN32)
    message(FATAL_ERROR "The desktop application requires Windows; use -DCAN_DUDE_BUILD_GUI=OFF for core tests.")
endif()
if(CAN_DUDE_BUILD_GUI OR CAN_DUDE_CHECK_UI)
    include(cmake/Desktop.cmake)
endif()
