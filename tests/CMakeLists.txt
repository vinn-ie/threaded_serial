cmake_minimum_required(VERSION 3.16)

# Fetch GoogleTest
include(FetchContent)
FetchContent_Declare(
  googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG        v1.14.0
)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

enable_testing()

# =============================================================================
# Ring Buffer Tests (no hardware required)
# =============================================================================
add_executable(ring_buffer_test ring_buffer_test.cpp)
target_link_libraries(ring_buffer_test PRIVATE threaded_serial GTest::gtest_main)
target_include_directories(ring_buffer_test PRIVATE ${CMAKE_SOURCE_DIR}/include)

# =============================================================================
# ThreadedSerial Unit Tests (no hardware required)
# =============================================================================
add_executable(threaded_serial_test threaded_serial_test.cpp)
target_link_libraries(threaded_serial_test PRIVATE threaded_serial GTest::gtest_main)
target_include_directories(threaded_serial_test PRIVATE ${CMAKE_SOURCE_DIR}/include)

# =============================================================================
# Virtual Serial Tests (requires socat at runtime)
# =============================================================================
add_executable(virtual_serial_test virtual_serial_test.cpp)
target_link_libraries(virtual_serial_test PRIVATE threaded_serial GTest::gtest_main)
target_include_directories(virtual_serial_test PRIVATE ${CMAKE_SOURCE_DIR}/include)

# =============================================================================
# Hardware Tests (requires two FTDI-TTL USB converters at runtime)
# =============================================================================
add_executable(hardware_serial_test hardware_serial_test.cpp)
target_link_libraries(hardware_serial_test PRIVATE threaded_serial GTest::gtest)
target_include_directories(hardware_serial_test PRIVATE ${CMAKE_SOURCE_DIR}/include)

# =============================================================================
# CPU Benchmark (standalone, not a test)
# =============================================================================
add_executable(cpu_benchmark cpu_benchmark.cpp)
target_link_libraries(cpu_benchmark PRIVATE threaded_serial)
target_include_directories(cpu_benchmark PRIVATE ${CMAKE_SOURCE_DIR}/include)

# =============================================================================
# Test Discovery
# =============================================================================
include(GoogleTest)

# Unit tests run without any setup
gtest_discover_tests(ring_buffer_test)
gtest_discover_tests(threaded_serial_test)

# Virtual serial tests and hardware tests are NOT added to ctest discovery
# They require external setup (socat/hardware) and are run manually or via scripts
# See: scripts/run_full_tests.sh, scripts/run_hardware_tests.sh
