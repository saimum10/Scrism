cmake_minimum_required(VERSION 3.22)
project(Scrism VERSION 0.10.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(SCRISM_BUILD_TESTS "Build unit tests" ON)
option(SCRISM_SANITIZE "Build with AddressSanitizer and UBSan" OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# The build tree mirrors the portable package layout:
#   <build>/portable/bin/scrism   ->   data/ is created next to bin/
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/portable/bin)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets Svg Network)
if(SCRISM_BUILD_TESTS)
    find_package(Qt6 6.4 REQUIRED COMPONENTS Test Concurrent)
endif()

add_library(scrism_options INTERFACE)
target_compile_options(scrism_options INTERFACE -Wall -Wextra -Wpedantic)
if(SCRISM_SANITIZE)
    target_compile_options(scrism_options INTERFACE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(scrism_options INTERFACE -fsanitize=address,undefined)
endif()

add_subdirectory(src)

# System-wide install (the portable package is laid out by the packaging step).
include(GNUInstallDirs)
install(TARGETS scrism RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY resources/desktop/icons/hicolor DESTINATION ${CMAKE_INSTALL_DATADIR}/icons)
install(FILES resources/desktop/scrism.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

if(SCRISM_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
