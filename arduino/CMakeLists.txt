cmake_minimum_required(VERSION 3.28.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(aop)

execute_process(
    COMMAND git rev-parse --short HEAD
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    OUTPUT_VARIABLE GIT_REVISION
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
)

target_compile_definitions(app PRIVATE
    PROJECT_VERSION="2.2.0"
    GIT_REVISION="${GIT_REVISION}"
)

add_subdirectory(lib/aop/aop)

target_sources(app PRIVATE
    include/hal/gpio.hpp
    include/hal/queue.hpp
    include/hal/task.hpp
    src/app/ActivityCounter.cpp
    src/app/ActivityCounter.hpp
    src/app/Bluetooth.cpp
    src/app/Bluetooth.hpp
    src/app/Buzzer.cpp
    src/app/Buzzer.hpp
    src/app/OutMux.cpp
    src/app/OutMux.hpp
    src/app/Settings.cpp
    src/app/Settings.hpp
    src/app/Shell.cpp
    src/app/Shell.hpp
    src/defs.h
    src/hal/zephyr/gpio.cpp
    src/hal/zephyr/mutex.cpp
    src/hal/zephyr/prefs.cpp
    src/hal/zephyr/queue.cpp
    src/hal/zephyr/rtc.cpp
    src/hal/zephyr/serial.cpp
    src/hal/zephyr/task.cpp
    src/hal/zephyr/time.cpp
    src/main.cpp
    src/zephyr/Bluetooth.cpp
    src/zephyr/Bluetooth.hpp
    src/zephyr/ShellService.c
    src/zephyr/ShellService.h
)

target_include_directories(app PRIVATE
    ./src
    ./include
    ./lib/aop
)

target_link_libraries(app PRIVATE aop)
