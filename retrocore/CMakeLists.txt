cmake_minimum_required(VERSION 3.15)
project(retrocore LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(retrocore STATIC
    src/retro_core.cpp
    src/retro_ansi.cpp
)

target_include_directories(retrocore PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(WIN32)
    target_compile_definitions(retrocore PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

# CLI test harness (renders to PPM so we can inspect output).
add_executable(retro_probe probe.cpp)
target_link_libraries(retro_probe PRIVATE retrocore)
