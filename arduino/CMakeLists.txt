cmake_minimum_required(VERSION 3.28.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(aop)

add_subdirectory(lib/aop/aop)

target_sources(app PRIVATE
    include/hal/gpio.hpp
    include/hal/queue.hpp
    include/hal/task.hpp
    src/app/ActivityCounter.cpp
    src/app/ActivityCounter.hpp
    src/app/Buzzer.cpp
    src/app/Buzzer.hpp
    src/app/Settings.cpp
    src/app/Settings.hpp
    src/defs.h
    src/hal/zephyr/gpio.cpp
    src/hal/zephyr/mutex.cpp
    src/hal/zephyr/prefs.cpp
    src/hal/zephyr/queue.cpp
    src/hal/zephyr/serial.cpp
    src/hal/zephyr/task.cpp
    src/hal/zephyr/time.cpp
    src/main.cpp
)

target_include_directories(app PRIVATE
    ./src
    ./include
    ./lib/aop
)

target_link_libraries(app PRIVATE aop)
