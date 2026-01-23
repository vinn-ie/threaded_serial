cmake_minimum_required(VERSION 3.16)

# Only set project if building standalone
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(threaded_serial_python)
    set(CMAKE_CXX_STANDARD 17)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    
    # When building standalone, fetch the parent project
    add_subdirectory(.. ${CMAKE_BINARY_DIR}/threaded_serial_build EXCLUDE_FROM_ALL)
endif()

# Find Python and pybind11
find_package(Python3 REQUIRED COMPONENTS Interpreter Development)
find_package(pybind11 CONFIG REQUIRED)

# Create the Python module
pybind11_add_module(threaded_serial_py
    src/bindings.cpp
)

target_link_libraries(threaded_serial_py PRIVATE threaded_serial)

# Set the output name - use underscore prefix to avoid conflict with package name
set_target_properties(threaded_serial_py PROPERTIES
    OUTPUT_NAME "_threaded_serial"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/threaded_serial"
)
