cmake_minimum_required(VERSION 3.16)
project(ocarina_native_engine LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(SDL2 REQUIRED)

add_executable(onengine
    src/main.cpp
    src/core/engine.cpp
)

target_include_directories(onengine PRIVATE src)
target_link_libraries(onengine PRIVATE SDL2::SDL2)
