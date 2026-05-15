cmake_minimum_required(VERSION 3.16)
project(KvadraAccelFlow VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(ACCEL_BUILD_TESTS "Build protocol and filter tests" ON)

find_package(Threads REQUIRED)

add_library(accel_common
        src/common/config.cpp
        src/common/duplicate_filter.cpp
        src/common/logger.cpp
        src/common/protocol.cpp
        src/common/sensor_emulator.cpp
        src/common/socket.cpp)

target_include_directories(accel_common PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_link_libraries(accel_common PUBLIC Threads::Threads)

if (CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(accel_common PRIVATE -Wall -Wextra -Wpedantic)
endif ()

add_executable(accel_server src/apps/server_main.cpp)
target_link_libraries(accel_server PRIVATE accel_common)

add_executable(accel_node_a src/apps/node_a_main.cpp)
target_link_libraries(accel_node_a PRIVATE accel_common)

add_executable(accel_node_b src/apps/node_b_main.cpp)
target_link_libraries(accel_node_b PRIVATE accel_common)

if (ACCEL_BUILD_TESTS)
    enable_testing()
    add_executable(protocol_tests tests/protocol_tests.cpp)
    target_link_libraries(protocol_tests PRIVATE accel_common)
    add_test(NAME protocol_tests COMMAND protocol_tests)
endif ()
