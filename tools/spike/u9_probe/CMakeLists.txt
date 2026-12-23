# SPIKE (THROWAWAY): standalone build for the U9 capability probe.
# Desktop dev build: cmake -S tools/spike/u9_probe -B build_probe && cmake --build build_probe
# Requires SDL2 and GLES 3 headers (Debian/Ubuntu: libsdl2-dev libgles-dev).
# The Android build is added in the APK workflow; it is not set up yet.
cmake_minimum_required(VERSION 3.16)
project(u9_probe LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(SDL2 REQUIRED)

add_executable(u9_probe probe.cpp)
target_link_libraries(u9_probe PRIVATE SDL2::SDL2 GLESv2)
