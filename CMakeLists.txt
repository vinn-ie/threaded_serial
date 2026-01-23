cmake_minimum_required(VERSION 3.16)
project(threaded_serial VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(BUILD_EXAMPLES "Build example applications" OFF)
option(BUILD_TESTS "Build test suite" OFF)
option(BUILD_PYTHON_BINDINGS "Build Python bindings using pybind11" OFF)

# Enable testing early so CTest finds our tests
if(BUILD_TESTS)
  enable_testing()
endif()

# Fetch wjwwood/serial library source and build it ourselves
# Pinned to specific commit for reproducible builds (2022-09-18)
include(FetchContent)
FetchContent_Declare(
  serial_src
  GIT_REPOSITORY https://github.com/wjwwood/serial.git
  GIT_TAG        69e0372cf0d3796e84ce9a09aff1d74496f68720
)
FetchContent_GetProperties(serial_src)
if(NOT serial_src_POPULATED)
  FetchContent_Populate(serial_src)
endif()

# Build serial library from source manually (avoiding its CMakeLists)
set(SERIAL_SOURCES
  ${serial_src_SOURCE_DIR}/src/serial.cc
)

# Platform-specific sources
if(APPLE OR UNIX)
  list(APPEND SERIAL_SOURCES
    ${serial_src_SOURCE_DIR}/src/impl/unix.cc
    ${serial_src_SOURCE_DIR}/src/impl/list_ports/list_ports_linux.cc
  )
elseif(WIN32)
  list(APPEND SERIAL_SOURCES
    ${serial_src_SOURCE_DIR}/src/impl/win.cc
    ${serial_src_SOURCE_DIR}/src/impl/list_ports/list_ports_win.cc
  )
endif()

add_library(serial STATIC ${SERIAL_SOURCES})
target_include_directories(serial 
  PUBLIC 
    $<BUILD_INTERFACE:${serial_src_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

# Platform-specific setup for serial library
if(APPLE)
  find_library(IOKIT_LIBRARY IOKit)
  find_library(FOUNDATION_LIBRARY Foundation)
  target_link_libraries(serial PUBLIC ${IOKIT_LIBRARY} ${FOUNDATION_LIBRARY})
elseif(UNIX)
  target_link_libraries(serial PUBLIC rt pthread)
endif()

# Library target
add_library(threaded_serial
  src/threaded_serial.cpp
)

target_include_directories(threaded_serial
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

target_link_libraries(threaded_serial
  PUBLIC
    serial
)

# Platform-specific threading library
find_package(Threads REQUIRED)
target_link_libraries(threaded_serial PUBLIC Threads::Threads)

# Install targets
install(TARGETS threaded_serial serial
  EXPORT threaded_serial_targets
  LIBRARY DESTINATION lib
  ARCHIVE DESTINATION lib
  RUNTIME DESTINATION bin
  INCLUDES DESTINATION include
)

install(DIRECTORY include/
  DESTINATION include
)

install(EXPORT threaded_serial_targets
  FILE threaded_serial-targets.cmake
  NAMESPACE threaded_serial::
  DESTINATION lib/cmake/threaded_serial
)

# Generate config file for find_package support
include(CMakePackageConfigHelpers)
write_basic_package_version_file(
  "${CMAKE_CURRENT_BINARY_DIR}/threaded_serial-config-version.cmake"
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion
)

configure_package_config_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/cmake/threaded_serial-config.cmake.in"
  "${CMAKE_CURRENT_BINARY_DIR}/threaded_serial-config.cmake"
  INSTALL_DESTINATION lib/cmake/threaded_serial
)

install(FILES
  "${CMAKE_CURRENT_BINARY_DIR}/threaded_serial-config.cmake"
  "${CMAKE_CURRENT_BINARY_DIR}/threaded_serial-config-version.cmake"
  DESTINATION lib/cmake/threaded_serial
)

# Examples
if(BUILD_EXAMPLES)
  add_subdirectory(examples)
endif()

# Tests
if(BUILD_TESTS)
  add_subdirectory(tests)
endif()

# Python bindings
if(BUILD_PYTHON_BINDINGS)
  add_subdirectory(python)
endif()