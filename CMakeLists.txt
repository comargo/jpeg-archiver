cmake_minimum_required(VERSION 3.16)

project(jpeg-archiver LANGUAGES C CXX)

option(BUILD_GUI "Build the Qt GUI (jpeg-archiver)" ON)
option(BUILD_TESTS "Build the GoogleTest test suite" ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# libjpeg is looked up once here so that every subdirectory (library, tests)
# sees the same JPEG::JPEG target.
if(WIN32)
    include(jpeg-recompress/FindJpegTurbo.cmake)
else()
    find_package(JPEG REQUIRED)
endif()

add_subdirectory(jpeg-recompress)
add_subdirectory(jpeg-archiver-cli)
if(BUILD_GUI)
    add_subdirectory(jpeg-archiver-gui)
endif()

if(BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
