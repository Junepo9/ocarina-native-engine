cmake_minimum_required(VERSION 3.16)
project(ocarina_native_engine LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(ONENGINE_BUILD_TESTS "Build unit and smoke tests" ON)

find_package(SDL2 REQUIRED)

function(onengine_enable_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

add_library(onengine_core STATIC
    src/core/engine.cpp
)
target_include_directories(onengine_core PUBLIC src)
onengine_enable_warnings(onengine_core)

if(TARGET SDL2::SDL2)
    target_link_libraries(onengine_core PUBLIC SDL2::SDL2)
else()
    target_include_directories(onengine_core PUBLIC ${SDL2_INCLUDE_DIRS})
    target_link_libraries(onengine_core PUBLIC ${SDL2_LIBRARIES})
endif()

add_executable(onengine
    src/main.cpp
)
target_link_libraries(onengine PRIVATE onengine_core)
if(TARGET SDL2::SDL2main AND WIN32)
    target_link_libraries(onengine PRIVATE SDL2::SDL2main)
endif()
onengine_enable_warnings(onengine)

if(ONENGINE_BUILD_TESTS)
    include(CTest)
    enable_testing()

    add_executable(onengine_tests
        tests/test_engine.cpp
    )
    target_link_libraries(onengine_tests PRIVATE onengine_core)
    onengine_enable_warnings(onengine_tests)

    add_test(NAME core_tests COMMAND onengine_tests)
    set_tests_properties(core_tests PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy")

    add_test(NAME smoke_frames COMMAND onengine --frames 5)
    set_tests_properties(smoke_frames PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy")
endif()
