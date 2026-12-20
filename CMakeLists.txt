cmake_minimum_required(VERSION 3.20)
project(restaurant LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

option(ENABLE_TSAN "Build with ThreadSanitizer" OFF)

find_package(Threads REQUIRED)

add_executable(restaurant
    src/main.cpp
    src/event_log.cpp
    src/order_buffer.cpp
    src/order_ledger.cpp
    src/simulation.cpp
    src/staff.cpp
)

target_compile_options(restaurant PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(restaurant PRIVATE Threads::Threads)

if(ENABLE_TSAN)
    target_compile_options(restaurant PRIVATE -fsanitize=thread -g -O1)
    target_link_options(restaurant PRIVATE -fsanitize=thread)
endif()
