cmake_minimum_required(VERSION 3.16)

project(AopTest)

include(FetchContent)
FetchContent_Declare(
    DocTest
    GIT_REPOSITORY "https://github.com/doctest/doctest"
    GIT_TAG "v2.5.2"
)

FetchContent_Declare(
    fmt
    GIT_REPOSITORY "https://github.com/fmtlib/fmt"
    GIT_TAG "10.2.1"
)

FetchContent_MakeAvailable(DocTest fmt)
include_directories(${doctest_SOURCE_DIR})

set(CMAKE_CXX_STANDARD 20)
add_definitions(-DBUILD_TEST)
add_compile_options("$<$<CONFIG:DEBUG>:-fsanitize=address>")
add_link_options("$<$<CONFIG:DEBUG>:-fsanitize=address>")

add_subdirectory(aop)

add_executable(test-aop
    PunchCardTest.cpp
    PunchTest.cpp
    RecorderTest.cpp
    RingBufferTest.cpp
    TZTest.cpp
    test.cpp
)
target_link_libraries(test-aop aop)

add_executable(aop-cli
    cli.cpp
)
target_compile_definitions(aop-cli PRIVATE BUILD_CLI)
target_link_libraries(aop-cli aop)

add_executable(aop-tui
    tui.cpp
)
target_compile_definitions(aop-tui PRIVATE BUILD_TUI)
target_link_libraries(aop-tui aop fmt::fmt)
enable_testing()

add_test(aop test-aop)
