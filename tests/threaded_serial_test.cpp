/**
 * @file threaded_serial_test.cpp
 * @brief Unit tests for the ThreadedSerial class
 *
 * Tests core functionality without requiring serial hardware.
 * Covers configuration, status, buffer operations, move semantics,
 * start/stop edge cases, and callback safety.
 */

#include <gtest/gtest.h>
#include <threaded_serial/threaded_serial.hpp>
#include <threaded_serial/config.hpp>

#include <atomic>
#include <chrono>
#include <thread>

using namespace threaded_serial;

class ThreadedSerialTest : public ::testing::Test {
protected:
    void SetUp() override {
        unsetenv("SERIAL_PORT");
    }
};

// ============================================================================
// Configuration Tests
// ============================================================================

TEST_F(ThreadedSerialTest, DefaultConfiguration) {
    ThreadedSerialConfig config;
    
    EXPECT_EQ(config.baud_rate, 115200);
    EXPECT_EQ(config.data_bits, 8);
    EXPECT_EQ(config.parity, Parity::None);
    EXPECT_EQ(config.stop_bits, StopBits::One);
    EXPECT_EQ(config.flow_control, FlowControl::None);
    EXPECT_EQ(config.rx_buffer_size, 4096);
    EXPECT_EQ(config.tx_buffer_size, 4096);
    EXPECT_FALSE(config.block_on_tx_full);
    EXPECT_EQ(config.tx_block_timeout_ms, 0);
}

TEST_F(ThreadedSerialTest, EnvironmentVariableFallback) {
    ThreadedSerialConfig config;
    config.port = "";
    
    EXPECT_EQ(config.get_effective_port(), "");
    
    setenv("SERIAL_PORT", "/dev/ttyTestEnv", 1);
    EXPECT_EQ(config.get_effective_port(), "/dev/ttyTestEnv");
    
    config.port = "/dev/ttyExplicit";
    EXPECT_EQ(config.get_effective_port(), "/dev/ttyExplicit");
    
    unsetenv("SERIAL_PORT");
}

TEST_F(ThreadedSerialTest, ConstructionWithConfig) {
    ThreadedSerialConfig config;
    config.port = "/dev/ttyUSB0";
    config.baud_rate = 9600;

    ThreadedSerial serial(config);
    
    EXPECT_FALSE(serial.is_running());
    EXPECT_EQ(serial.get_port(), "/dev/ttyUSB0");
    EXPECT_EQ(serial.get_baud_rate(), 9600);
}

TEST_F(ThreadedSerialTest, StartWithoutPortFails) {
    ThreadedSerialConfig config;
    config.port = "";
    
    ThreadedSerial serial(config);
    
    EXPECT_FALSE(serial.start());
    EXPECT_FALSE(serial.is_running());
    EXPECT_FALSE(serial.get_last_error().empty());
}

// ============================================================================
// Status Tests
// ============================================================================

TEST_F(ThreadedSerialTest, InitialStatus) {
    ThreadedSerialConfig config;
    config.port = "/dev/ttyUSB0";
    
    ThreadedSerial serial(config);
    auto status = serial.get_status();
    
    EXPECT_FALSE(status.read_thread_running);
    EXPECT_FALSE(status.write_thread_running);
    EXPECT_FALSE(status.is_connected);
    EXPECT_EQ(status.bytes_received, 0);
    EXPECT_EQ(status.bytes_transmitted, 0);
    EXPECT_EQ(status.bytes_dropped_rx, 0);
    EXPECT_EQ(status.bytes_dropped_tx, 0);
}

TEST_F(ThreadedSerialTest, StatusAfterFailedStart) {
    ThreadedSerialConfig config;
    config.port = "/dev/nonexistent";
    
    ThreadedSerial serial(config);
    serial.start();
    
    auto status = serial.get_status();
    
    EXPECT_FALSE(status.is_connected);
    EXPECT_FALSE(status.read_thread_running);
    EXPECT_FALSE(status.write_thread_running);
    EXPECT_FALSE(status.last_error.empty());
}

// ============================================================================
// Buffer Operations (Without Hardware)
// ============================================================================

TEST_F(ThreadedSerialTest, WriteToStoppedSerial) {
    ThreadedSerialConfig config;
    config.port = "/dev/ttyUSB0";
    
    ThreadedSerial serial(config);
    
    std::vector<uint8_t> data = {1, 2, 3, 4, 5};
    EXPECT_EQ(serial.write(data.data(), data.size()), 0);
    EXPECT_EQ(serial.write("hello"), 0);
    EXPECT_FALSE(serial.write(static_cast<uint8_t>(0xFF)));
}

TEST_F(ThreadedSerialTest, ReadFromStoppedSerial) {
    ThreadedSerialConfig config;
    config.port = "/dev/ttyUSB0";
    
    ThreadedSerial serial(config);
    
    EXPECT_TRUE(serial.read().empty());
    EXPECT_FALSE(serial.read_byte().has_value());
    EXPECT_EQ(serial.available(), 0);
}

TEST_F(ThreadedSerialTest, OperationsWhileStopped) {
    ThreadedSerialConfig config;
    config.port = "/dev/nonexistent";
    
    ThreadedSerial serial(config);
    
    std::vector<uint8_t> data = {1, 2, 3};
    EXPECT_EQ(serial.write(data.data(), data.size()), 0);
    EXPECT_TRUE(serial.read().empty());
    EXPECT_TRUE(serial.flush(100));
    serial.clear_rx_buffer();
    serial.clear_tx_buffer();
    
    auto status = serial.get_status();
    EXPECT_FALSE(status.is_connected);
}

// ============================================================================
// Move Semantics Tests
// ============================================================================

TEST_F(ThreadedSerialTest, MoveConstruction) {
    ThreadedSerialConfig config;
    config.port = "/dev/ttyUSB0";
    config.baud_rate = 9600;
    
    ThreadedSerial serial1(config);
    ThreadedSerial serial2(std::move(serial1));
    
    EXPECT_EQ(serial2.get_port(), "/dev/ttyUSB0");
    EXPECT_EQ(serial2.get_baud_rate(), 9600);
}

TEST_F(ThreadedSerialTest, MoveAssignment) {
    ThreadedSerialConfig config1;
    config1.port = "/dev/ttyUSB0";
    config1.baud_rate = 9600;
    
    ThreadedSerialConfig config2;
    config2.port = "/dev/ttyUSB1";
    config2.baud_rate = 115200;
    
    ThreadedSerial serial1(config1);
    ThreadedSerial serial2(config2);
    
    serial2 = std::move(serial1);
    
    EXPECT_EQ(serial2.get_port(), "/dev/ttyUSB0");
    EXPECT_EQ(serial2.get_baud_rate(), 9600);
}

// ============================================================================
// Start/Stop Edge Cases
// ============================================================================

TEST_F(ThreadedSerialTest, StartStopStart) {
    ThreadedSerialConfig config;
    config.port = "/dev/nonexistent_port_12345";
    
    ThreadedSerial serial(config);
    
    EXPECT_FALSE(serial.start());
    serial.stop();
    EXPECT_FALSE(serial.start());
}

TEST_F(ThreadedSerialTest, DoubleStop) {
    ThreadedSerialConfig config;
    config.port = "/dev/nonexistent";
    
    ThreadedSerial serial(config);
    
    serial.stop();
    serial.stop();
    serial.stop();
    
    SUCCEED();
}

TEST_F(ThreadedSerialTest, RapidStartStopCycles) {
    ThreadedSerialConfig config;
    config.port = "/dev/nonexistent";
    
    ThreadedSerial serial(config);
    
    for (int i = 0; i < 50; i++) {
        serial.start();
        serial.stop();
    }
    
    SUCCEED();
}

// ============================================================================
// Callback Safety
// ============================================================================

TEST_F(ThreadedSerialTest, NullCallbacks) {
    ThreadedSerialConfig config;
    config.port = "/dev/nonexistent";
    config.data_received_callback = nullptr;
    config.connection_state_callback = nullptr;
    config.rx_overflow_callback = nullptr;
    config.tx_overflow_callback = nullptr;
    
    ThreadedSerial serial(config);
    serial.start();
    serial.stop();
    
    SUCCEED();
}

TEST_F(ThreadedSerialTest, CallbackModificationWhileStopped) {
    ThreadedSerialConfig config;
    config.port = "/dev/nonexistent";
    
    ThreadedSerial serial(config);
    
    serial.set_data_received_callback([](const uint8_t*, size_t) {});
    serial.set_connection_state_callback([](bool, const std::string&) {});
    serial.set_rx_overflow_callback([](size_t) {});
    serial.set_tx_overflow_callback([](size_t) {});
    
    serial.set_data_received_callback(nullptr);
    serial.set_connection_state_callback(nullptr);
    
    SUCCEED();
}

// ============================================================================
// Concurrent Access (thread safety)
// ============================================================================

TEST_F(ThreadedSerialTest, ConcurrentOperations) {
    ThreadedSerialConfig config;
    config.port = "/dev/nonexistent";
    
    ThreadedSerial serial(config);
    std::atomic<bool> stop{false};

    std::thread modifier([&]() {
        while (!stop) {
            serial.set_data_received_callback([](const uint8_t*, size_t) {});
            serial.set_rx_overflow_callback([](size_t) {});
        }
    });

    std::thread querier([&]() {
        while (!stop) {
            auto status = serial.get_status();
            (void)status;
        }
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    stop = true;

    modifier.join();
    querier.join();

    SUCCEED();
}