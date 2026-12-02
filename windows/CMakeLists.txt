# Scrism for Windows. A separate build of the same program: it takes the shared parts from
# the Linux version (copied into windows/src), leaves out what only works on Linux (the Virtual
# Webcam, which needs v4l2loopback) and has its own process handling (Job Objects).
#
# The Linux build (../CMakeLists.txt) does not know about this folder and is not changed by it.
#
#   cmake -S windows -B build/windows -G Ninja -DCMAKE_BUILD_TYPE=Release \
#         -DCMAKE_PREFIX_PATH=<Qt 6 for MinGW or MSVC> -DSCRISM_VERSION=0.10.0
#   cmake --build build/windows        ->  build/windows/portable/Scrism.exe
#
# windows/packaging/package.ps1 turns that into the portable zip file.
cmake_minimum_required(VERSION 3.22)
project(ScrismWindows VERSION 0.10.0 LANGUAGES CXX)

set(SCRISM_VERSION "${PROJECT_VERSION}" CACHE STRING "Version of the program and of the package, x.y.z")
if(NOT SCRISM_VERSION MATCHES "^([0-9]+)\\.([0-9]+)\\.([0-9]+)$")
    message(FATAL_ERROR "SCRISM_VERSION must look like 1.2.3, not \"${SCRISM_VERSION}\"")
endif()
set(SCRISM_VERSION_MAJOR ${CMAKE_MATCH_1})
set(SCRISM_VERSION_MINOR ${CMAKE_MATCH_2})
set(SCRISM_VERSION_PATCH ${CMAKE_MATCH_3})

if(WIN32)
    enable_language(RC) # the icon and version resource of Scrism.exe (src/CMakeLists.txt)
else()
    message(WARNING "This folder builds Scrism for Windows. On Linux use the CMakeLists.txt in the main folder.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# <build>/portable/Scrism.exe : the folder is what package.ps1 starts from.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/portable)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets Svg Network)

add_library(scrism_options INTERFACE)
if(MSVC)
    target_compile_options(scrism_options INTERFACE /W3 /utf-8 /permissive-)
else()
    target_compile_options(scrism_options INTERFACE -Wall -Wextra)
endif()

add_subdirectory(src)
