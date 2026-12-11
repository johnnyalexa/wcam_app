cmake_minimum_required(VERSION 3.16)

project(wcam_app LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(PkgConfig REQUIRED)
pkg_check_modules(
    GSTREAMER
    REQUIRED
    IMPORTED_TARGET
    gstreamer-1.0>=1.16
    gstreamer-webrtc-1.0>=1.16
    gstreamer-sdp-1.0>=1.16
)
pkg_check_modules(
    JSON_GLIB
    REQUIRED
    IMPORTED_TARGET
    json-glib-1.0
)
pkg_check_modules(LIBSOUP3 QUIET IMPORTED_TARGET libsoup-3.0)
if(LIBSOUP3_FOUND)
    set(LIBSOUP_TARGET PkgConfig::LIBSOUP3)
else()
    pkg_check_modules(LIBSOUP2 REQUIRED IMPORTED_TARGET libsoup-2.4)
    set(LIBSOUP_TARGET PkgConfig::LIBSOUP2)
endif()

option(BUILD_TESTING "Build test executables" OFF)

file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/web")
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/web/index.html"
    "${CMAKE_CURRENT_BINARY_DIR}/web/index.html"
    COPYONLY
)

add_executable(wcam_app
    src/camera_sources.cpp
    src/main.cpp
    src/video_processing.cpp
    src/video_preview.cpp
    src/web_stream.cpp
)

target_include_directories(wcam_app
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(wcam_app
    PRIVATE
        PkgConfig::GSTREAMER
        PkgConfig::JSON_GLIB
        ${LIBSOUP_TARGET}
)

if(LIBSOUP3_FOUND)
    target_compile_definitions(wcam_app PRIVATE WCAM_USE_LIBSOUP3)
endif()

target_compile_definitions(wcam_app
    PRIVATE
        WCAM_WEB_PAGE_PATH="${CMAKE_CURRENT_BINARY_DIR}/web/index.html"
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
    pkg_check_modules(GSTREAMER_APP REQUIRED IMPORTED_TARGET gstreamer-app-1.0)
    enable_testing()
    add_executable(frame_rate_test tests/frame_rate.cpp)
    target_include_directories(frame_rate_test
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    add_test(NAME frame_rate COMMAND frame_rate_test)

    add_test(
        NAME cli
        COMMAND bash
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/cli.sh"
            "$<TARGET_FILE:wcam_app>"
    )
    add_test(
        NAME interactive_controls
        COMMAND bash
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/interactive_controls.sh"
            "$<TARGET_FILE:wcam_app>"
    )
    set_tests_properties(
        interactive_controls
        PROPERTIES
            SKIP_RETURN_CODE 77
            TIMEOUT 60
    )

    add_executable(video_processing_test
        src/video_processing.cpp
        tests/video_processing.cpp
    )
    target_include_directories(video_processing_test
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_link_libraries(video_processing_test
        PRIVATE
            PkgConfig::GSTREAMER
            PkgConfig::GSTREAMER_APP
    )
    add_test(NAME video_processing COMMAND video_processing_test)
endif()
