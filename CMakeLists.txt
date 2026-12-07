cmake_minimum_required(VERSION 3.16)

project(wcam_app LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(PkgConfig REQUIRED)
pkg_check_modules(GSTREAMER REQUIRED IMPORTED_TARGET gstreamer-1.0)

option(BUILD_TESTING "Build test executables" OFF)

add_executable(wcam_app
    src/camera_sources.cpp
    src/main.cpp
    src/video_preview.cpp
)

target_include_directories(wcam_app
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(wcam_app
    PRIVATE
        PkgConfig::GSTREAMER
)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(wcam_app
        PRIVATE
            -Wall
            -Wextra
            -Wpedantic
    )
endif()

if(BUILD_TESTING)
    enable_testing()
    add_test(
        NAME cli
        COMMAND bash
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/cli.sh"
            "$<TARGET_FILE:wcam_app>"
    )
endif()
