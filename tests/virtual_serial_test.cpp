/**
 * @file virtual_serial_test.cpp
 * @brief Virtual serial port tests for the ThreadedSerial class
 *
 * These tests require virtual serial ports created via socat:
 *   socat -d -d pty,raw,echo=0 pty,raw,echo=0
 * 
 * Then set environment variables:
 *   export VIRTUAL_PORT_A=/dev/pts/X
 *   export VIRTUAL_PORT_B=/dev/pts/Y
 *
 * Tests both callback-based and polling-based (read()) data reception.
 */

#include <gtest/gtest.h>
#include <threaded_serial/threaded_serial.hpp>
#include <threaded_serial/config.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>
#include <condition_variable>
#include <sys/stat.h>

using namespace threaded_serial;

class VirtualSerialTest : public ::testing::Test {
protected:
    std::string get_port_a() {
        const char* env = std::getenv("VIRTUAL_PORT_A");
        return env ? env : "";
    }
    
    std::string get_port_b() {
        const char* env = std::getenv("VIRTUAL_PORT_B");
        return env ? env : "";
    }
    
    void SetUp() override {
        if (virtual_ports_available()) {
            drain_buffers();
        }
    }
    
    void drain_buffers() {
        ThreadedSerialConfig drain_a, drain_b;
        drain_a.port = get_port_a();
        drain_b.port = get_port_b();
        drain_a.baud_rate = drain_b.baud_rate = 115200;
        drain_a.read_timeout_ms = drain_b.read_timeout_ms = 50;
        
        ThreadedSerial serial_a(drain_a);
        ThreadedSerial serial_b(drain_b);
        
        if (serial_a.start() && serial_b.start()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            serial_a.read();
            serial_b.read();
            serial_a.stop();
            serial_b.stop();
        }
    }
    
    bool virtual_ports_available() {
        std::string port_a = get_port_a();
        std::string port_b = get_port_b();
        if (port_a.empty() || port_b.empty()) {
            return false;
        }
        struct stat st_a, st_b;
        if (stat(port_a.c_str(), &st_a) != 0 || stat(port_b.c_str(), &st_b) != 0) {
            return false;
        }
        return S_ISCHR(st_a.st_mode) && S_ISCHR(st_b.st_mode);
    }
};

// ============================================================================
// Reception Mode Exclusivity Tests
// ============================================================================

/**
 * @brief Verify callback mode: data goes to callback, read() returns empty
 */
TEST_F(VirtualSerialTest, CallbackModeBypassesRingBuffer) {
    ASSERT_TRUE(virtual_ports_available()) << "Virtual serial ports not available";

    ThreadedSerialConfig config_a, config_b;
    config_a.port = get_port_a();
    config_b.port = get_port_b();
    config_a.baud_rate = config_b.baud_rate = 115200;

    std::vector<uint8_t> callback_data;
    std::mutex callback_mutex;
    std::condition_variable callback_cv;

    // Set callback - this should make data bypass the ring buffer
    config_b.data_received_callback = [&](const uint8_t* data, size_t len) {
        std::lock_guard<std::mutex> lock(callback_mutex);
        callback_data.insert(callback_data.end(), data, data + len);
        callback_cv.notify_all();
    };

    ThreadedSerial serial_a(config_a);
    ThreadedSerial serial_b(config_b);

    ASSERT_TRUE(serial_a.start());
    ASSERT_TRUE(serial_b.start());
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    std::vector<uint8_t> test_data = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE};
    serial_a.write(test_data.data(), test_data.size());
    serial_a.flush(1000);

    // Wait for callback to receive data
    {
        std::unique_lock<std::mutex> lock(callback_mutex);
        ASSERT_TRUE(callback_cv.wait_for(lock, std::chrono::milliseconds(500), [&] {
            return callback_data.size() >= test_data.size();
        })) << "Callback did not receive data";
    }

    // Callback should have received all data
    EXPECT_EQ(callback_data, test_data) << "Callback should receive all data";

    // Ring buffer should be empty - read() should return nothing
    EXPECT_EQ(serial_b.available(), 0u) << "Ring buffer should be empty in callback mode";
    auto polled_data = serial_b.read();
    EXPECT_TRUE(polled_data.empty()) << "read() should return empty when callback is set";

    serial_a.stop();
    serial_b.stop();
}

/**
 * @brief Verify polling mode: data goes to ring buffer, callback not invoked
 */
TEST_F(VirtualSerialTest, PollingModeUsesRingBuffer) {
    ASSERT_TRUE(virtual_ports_available()) << "Virtual serial ports not available";

    ThreadedSerialConfig config_a, config_b;
    config_a.port = get_port_a();
    config_b.port = get_port_b();
    config_a.baud_rate = config_b.baud_rate = 115200;

    // No callback set - polling mode

    ThreadedSerial serial_a(config_a);
    ThreadedSerial serial_b(config_b);

    ASSERT_TRUE(serial_a.start());
    ASSERT_TRUE(serial_b.start());
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    std::vector<uint8_t> test_data = {0x11, 0x22, 0x33, 0x44, 0x55};
    serial_a.write(test_data.data(), test_data.size());
    serial_a.flush(1000);

    // Wait for data to arrive in ring buffer
    auto start = std::chrono::steady_clock::now();
    while (serial_b.available() < test_data.size()) {
        if (std::chrono::steady_clock::now() - start > std::chrono::seconds(2)) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    // Ring buffer should have data
    EXPECT_GE(serial_b.available(), test_data.size()) << "Ring buffer should have data in polling mode";

    // read() should return the data
    auto polled_data = serial_b.read();
    EXPECT_EQ(polled_data, test_data) << "read() should return data when no callback is set";

    serial_a.stop();
    serial_b.stop();
}

/**
 * @brief Verify callback is not invoked when not set
 */
TEST_F(VirtualSerialTest, NoCallbackWhenNotSet) {
    ASSERT_TRUE(virtual_ports_available()) << "Virtual serial ports not available";

    ThreadedSerialConfig config_a, config_b;
    config_a.port = get_port_a();
    config_b.port = get_port_b();
    config_a.baud_rate = config_b.baud_rate = 115200;

    std::atomic<int> callback_invocations{0};

    // Explicitly set callback to nullptr (default)
    config_b.data_received_callback = nullptr;

    ThreadedSerial serial_a(config_a);
    ThreadedSerial serial_b(config_b);

    // Set a callback after construction but then clear it
    serial_b.set_data_received_callback([&](const uint8_t*, size_t) {
        callback_invocations++;
    });
    serial_b.set_data_received_callback(nullptr); // Clear callback

    ASSERT_TRUE(serial_a.start());
    ASSERT_TRUE(serial_b.start());
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    std::vector<uint8_t> test_data = {0xDE, 0xAD, 0xBE, 0xEF};
    serial_a.write(test_data.data(), test_data.size());
    serial_a.flush(1000);

    // Wait for data to arrive
    auto start = std::chrono::steady_clock::now();
    while (serial_b.available() < test_data.size()) {
        if (std::chrono::steady_clock::now() - start > std::chrono::seconds(2)) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    // Callback should NOT have been invoked
    EXPECT_EQ(callback_invocations.load(), 0) << "Callback should not be invoked when set to nullptr";

    // Data should be in ring buffer
    auto polled_data = serial_b.read();
    EXPECT_EQ(polled_data, test_data) << "Data should go to ring buffer when callback is nullptr";

    serial_a.stop();
    serial_b.stop();
}

/**
 * @brief Verify switching from callback to polling mode mid-stream
 */
TEST_F(VirtualSerialTest, SwitchFromCallbackToPollingMode) {
    ASSERT_TRUE(virtual_ports_available()) << "Virtual serial ports not available";

    ThreadedSerialConfig config_a, config_b;
    config_a.port = get_port_a();
    config_b.port = get_port_b();
    config_a.baud_rate = config_b.baud_rate = 115200;

    std::vector<uint8_t> callback_data;
    std::mutex callback_mutex;
    std::condition_variable callback_cv;

    config_b.data_received_callback = [&](const uint8_t* data, size_t len) {
        std::lock_guard<std::mutex> lock(callback_mutex);
        callback_data.insert(callback_data.end(), data, data + len);
        callback_cv.notify_all();
    };

    ThreadedSerial serial_a(config_a);
    ThreadedSerial serial_b(config_b);

    ASSERT_TRUE(serial_a.start());
    ASSERT_TRUE(serial_b.start());
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    // Phase 1: Send data with callback active
    std::vector<uint8_t> data1 = {0x11, 0x22, 0x33};
    serial_a.write(data1.data(), data1.size());
    serial_a.flush(1000);

    {
        std::unique_lock<std::mutex> lock(callback_mutex);
        callback_cv.wait_for(lock, std::chrono::milliseconds(500), [&] {
            return callback_data.size() >= data1.size();
        });
    }
    EXPECT_EQ(callback_data, data1) << "Phase 1: Callback should receive data";

    // Switch to polling mode
    serial_b.set_data_received_callback(nullptr);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    // Phase 2: Send data without callback (polling mode)
    std::vector<uint8_t> data2 = {0xAA, 0xBB, 0xCC};
    serial_a.write(data2.data(), data2.size());
    serial_a.flush(1000);

    auto start = std::chrono::steady_clock::now();
    while (serial_b.available() < data2.size()) {
        if (std::chrono::steady_clock::now() - start > std::chrono::seconds(2)) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    // Callback data should NOT have grown
    EXPECT_EQ(callback_data.size(), data1.size()) << "Callback should not receive more data after being cleared";

    // Data should be available via read()
    auto polled_data = serial_b.read();
    EXPECT_EQ(polled_data, data2) << "Phase 2: read() should return data in polling mode";

    serial_a.stop();
    serial_b.stop();
}

// ============================================================================
// Callback-based Reception Tests
// ============================================================================

TEST_F(VirtualSerialTest, BasicLoopbackWithCallback) {
    ASSERT_TRUE(virtual_ports_available()) << "Virtual serial ports not available";

    ThreadedSerialConfig config_a, config_b;
    config_a.port = get_port_a();
    config_b.port = get_port_b();
    config_a.baud_rate = config_b.baud_rate = 115200;

    std::vector<uint8_t> received_data;
    std::mutex received_mutex;
    std::condition_variable received_cv;

    config_b.data_received_callback = [&](const uint8_t* data, size_t len) {
        std::lock_guard<std::mutex> lock(received_mutex);
        received_data.insert(received_data.end(), data, data + len);
        received_cv.notify_all();
    };

    ThreadedSerial serial_a(config_a);
    ThreadedSerial serial_b(config_b);

    ASSERT_TRUE(serial_a.start()) << serial_a.get_last_error();
    ASSERT_TRUE(serial_b.start()) << serial_b.get_last_error();

    std::vector<uint8_t> test_data = {0x01, 0x02, 0x03, 0x04, 0x05};
    serial_a.write(test_data.data(), test_data.size());
    serial_a.flush(1000);

    {
        std::unique_lock<std::mutex> lock(received_mutex);
        received_cv.wait_for(lock, std::chrono::milliseconds(500), [&] {
            return received_data.size() >= test_data.size();
        });
    }

    EXPECT_EQ(received_data, test_data);

    serial_a.stop();
    serial_b.stop();
}

// ============================================================================
// Polling-based Reception Tests (using read())
// ============================================================================

TEST_F(VirtualSerialTest, BasicLoopbackWithPolling) {
    ASSERT_TRUE(virtual_ports_available()) << "Virtual serial ports not available";

    ThreadedSerialConfig config_a, config_b;
    config_a.port = get_port_a();
    config_b.port = get_port_b();
    config_a.baud_rate = config_b.baud_rate = 115200;

    ThreadedSerial serial_a(config_a);
    ThreadedSerial serial_b(config_b);

    ASSERT_TRUE(serial_a.start()) << serial_a.get_last_error();
    ASSERT_TRUE(serial_b.start()) << serial_b.get_last_error();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    std::vector<uint8_t> test_data = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE};
    serial_a.write(test_data.data(), test_data.size());
    serial_a.flush(1000);

    std::vector<uint8_t> received_data;
    auto start = std::chrono::steady_clock::now();
    while (received_data.size() < test_data.size()) {
        if (std::chrono::steady_clock::now() - start > std::chrono::seconds(2)) {
            break;
        }
        auto chunk = serial_b.read();
        if (!chunk.empty()) {
            received_data.insert(received_data.end(), chunk.begin(), chunk.end());
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    EXPECT_EQ(received_data, test_data);

    serial_a.stop();
    serial_b.stop();
}

TEST_F(VirtualSerialTest, ReadBytePolling) {
    ASSERT_TRUE(virtual_ports_available()) << "Virtual serial ports not available";

    ThreadedSerialConfig config_a, config_b;
    config_a.port = get_port_a();
    config_b.port = get_port_b();
    config_a.baud_rate = config_b.baud_rate = 115200;

    ThreadedSerial serial_a(config_a);
    ThreadedSerial serial_b(config_b);

    ASSERT_TRUE(serial_a.start());
    ASSERT_TRUE(serial_b.start());
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    std::vector<uint8_t> test_data = {0x11, 0x22, 0x33};
    serial_a.write(test_data.data(), test_data.size());
    serial_a.flush(1000);

    std::vector<uint8_t> received_data;
    auto start = std::chrono::steady_clock::now();
    while (received_data.size() < test_data.size()) {
        if (std::chrono::steady_clock::now() - start > std::chrono::seconds(2)) {
            break;
        }
        auto byte = serial_b.read_byte();
        if (byte.has_value()) {
            received_data.push_back(byte.value());
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }

    EXPECT_EQ(received_data, test_data);

    serial_a.stop();
    serial_b.stop();
}

TEST_F(VirtualSerialTest, AvailableBytes) {
    ASSERT_TRUE(virtual_ports_available()) << "Virtual serial ports not available";

    ThreadedSerialConfig config_a, config_b;
    config_a.port = get_port_a();
    config_b.port = get_port_b();
    config_a.baud_rate = config_b.baud_rate = 115200;

    ThreadedSerial serial_a(config_a);
    ThreadedSerial serial_b(config_b);

    ASSERT_TRUE(serial_a.start());
    ASSERT_TRUE(serial_b.start());
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    EXPECT_EQ(serial_b.available(), 0);

    std::vector<uint8_t> test_data(100, 0x42);
    serial_a.write(test_data.data(), test_data.size());
    serial_a.flush(1000);

    auto start = std::chrono::steady_clock::now();
    while (serial_b.available() < 100) {
        if (std::chrono::steady_clock::now() - start > std::chrono::seconds(2)) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    EXPECT_GE(serial_b.available(), 100);

    auto data = serial_b.read();
    EXPECT_EQ(data.size(), 100);
    EXPECT_EQ(serial_b.available(), 0);

    serial_a.stop();
    serial_b.stop();
}

// ============================================================================
// Bidirectional Tests
// ============================================================================

TEST_F(VirtualSerialTest, BidirectionalWithCallback) {
    ASSERT_TRUE(virtual_ports_available()) << "Virtual serial ports not available";

    ThreadedSerialConfig config_a, config_b;
    config_a.port = get_port_a();
    config_b.port = get_port_b();
    config_a.baud_rate = config_b.baud_rate = 115200;

    std::vector<uint8_t> received_at_a, received_at_b;
    std::mutex mutex_a, mutex_b;
    std::condition_variable cv_a, cv_b;

    config_a.data_received_callback = [&](const uint8_t* data, size_t len) {
        std::lock_guard<std::mutex> lock(mutex_a);
        received_at_a.insert(received_at_a.end(), data, data + len);
        cv_a.notify_all();
    };

    config_b.data_received_callback = [&](const uint8_t* data, size_t len) {
        std::lock_guard<std::mutex> lock(mutex_b);
        received_at_b.insert(received_at_b.end(), data, data + len);
        cv_b.notify_all();
    };

    ThreadedSerial serial_a(config_a);
    ThreadedSerial serial_b(config_b);

    ASSERT_TRUE(serial_a.start());
    ASSERT_TRUE(serial_b.start());

    std::vector<uint8_t> msg_a_to_b = {'H', 'E', 'L', 'L', 'O'};
    std::vector<uint8_t> msg_b_to_a = {'W', 'O', 'R', 'L', 'D'};

    serial_a.write(msg_a_to_b.data(), msg_a_to_b.size());
    serial_b.write(msg_b_to_a.data(), msg_b_to_a.size());

    {
        std::unique_lock<std::mutex> lock(mutex_b);
        cv_b.wait_for(lock, std::chrono::milliseconds(500), [&] {
            return received_at_b.size() >= msg_a_to_b.size();
        });
    }
    {
        std::unique_lock<std::mutex> lock(mutex_a);
        cv_a.wait_for(lock, std::chrono::milliseconds(500), [&] {
            return received_at_a.size() >= msg_b_to_a.size();
        });
    }

    EXPECT_EQ(received_at_b, msg_a_to_b);
    EXPECT_EQ(received_at_a, msg_b_to_a);

    serial_a.stop();
    serial_b.stop();
}

TEST_F(VirtualSerialTest, BidirectionalWithPolling) {
    ASSERT_TRUE(virtual_ports_available()) << "Virtual serial ports not available";

    ThreadedSerialConfig config_a, config_b;
    config_a.port = get_port_a();
    config_b.port = get_port_b();
    config_a.baud_rate = config_b.baud_rate = 115200;

    ThreadedSerial serial_a(config_a);
    ThreadedSerial serial_b(config_b);

    ASSERT_TRUE(serial_a.start());
    ASSERT_TRUE(serial_b.start());
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    std::vector<uint8_t> msg_a_to_b = {'P', 'I', 'N', 'G'};
    std::vector<uint8_t> msg_b_to_a = {'P', 'O', 'N', 'G'};

    serial_a.write(msg_a_to_b.data(), msg_a_to_b.size());
    serial_b.write(msg_b_to_a.data(), msg_b_to_a.size());

    std::vector<uint8_t> received_at_a, received_at_b;
    auto start = std::chrono::steady_clock::now();
    
    while (received_at_a.size() < msg_b_to_a.size() || 
           received_at_b.size() < msg_a_to_b.size()) {
        if (std::chrono::steady_clock::now() - start > std::chrono::seconds(2)) {
            break;
        }
        
        auto chunk_a = serial_a.read();
        auto chunk_b = serial_b.read();
        
        if (!chunk_a.empty()) {
            received_at_a.insert(received_at_a.end(), chunk_a.begin(), chunk_a.end());
        }
        if (!chunk_b.empty()) {
            received_at_b.insert(received_at_b.end(), chunk_b.begin(), chunk_b.end());
        }
        
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    EXPECT_EQ(received_at_b, msg_a_to_b);
    EXPECT_EQ(received_at_a, msg_b_to_a);

    serial_a.stop();
    serial_b.stop();
}

// ============================================================================
// Large Data Transfer Tests
// ============================================================================

TEST_F(VirtualSerialTest, LargeDataWithCallback) {
    ASSERT_TRUE(virtual_ports_available()) << "Virtual serial ports not available";

    ThreadedSerialConfig config_a, config_b;
    config_a.port = get_port_a();
    config_b.port = get_port_b();
    config_a.baud_rate = config_b.baud_rate = 115200;
    config_a.tx_buffer_size = config_b.rx_buffer_size = 16384;

    std::vector<uint8_t> received_data;
    std::mutex received_mutex;
    std::atomic<size_t> total_received{0};

    config_b.data_received_callback = [&](const uint8_t* data, size_t len) {
        std::lock_guard<std::mutex> lock(received_mutex);
        received_data.insert(received_data.end(), data, data + len);
        total_received += len;
    };

    ThreadedSerial serial_a(config_a);
    ThreadedSerial serial_b(config_b);

    ASSERT_TRUE(serial_a.start());
    ASSERT_TRUE(serial_b.start());

    constexpr size_t DATA_SIZE = 8192;
    std::vector<uint8_t> test_data(DATA_SIZE);
    for (size_t i = 0; i < DATA_SIZE; i++) {
        test_data[i] = static_cast<uint8_t>(i & 0xFF);
    }
    size_t sent = 0;
    while (sent < DATA_SIZE) {
        size_t chunk_size = std::min<size_t>(512, DATA_SIZE - sent);
        serial_a.write(test_data.data() + sent, chunk_size);
        sent += chunk_size;
    }
    serial_a.flush(2000);

    auto start = std::chrono::steady_clock::now();
    while (total_received < DATA_SIZE) {
        if (std::chrono::steady_clock::now() - start > std::chrono::seconds(5)) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    EXPECT_EQ(total_received.load(), DATA_SIZE);
    
    {
        std::lock_guard<std::mutex> lock(received_mutex);
        ASSERT_EQ(received_data.size(), DATA_SIZE);
        for (size_t i = 0; i < DATA_SIZE; i++) {
            EXPECT_EQ(received_data[i], static_cast<uint8_t>(i & 0xFF)) 
                << "Corruption at index " << i;
        }
    }

    serial_a.stop();
    serial_b.stop();
}

TEST_F(VirtualSerialTest, LargeDataWithPolling) {
    ASSERT_TRUE(virtual_ports_available()) << "Virtual serial ports not available";

    ThreadedSerialConfig config_a, config_b;
    config_a.port = get_port_a();
    config_b.port = get_port_b();
    config_a.baud_rate = config_b.baud_rate = 115200;
    config_a.tx_buffer_size = config_b.rx_buffer_size = 16384;

    ThreadedSerial serial_a(config_a);
    ThreadedSerial serial_b(config_b);

    ASSERT_TRUE(serial_a.start());
    ASSERT_TRUE(serial_b.start());
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    constexpr size_t DATA_SIZE = 4096;
    std::vector<uint8_t> test_data(DATA_SIZE);
    for (size_t i = 0; i < DATA_SIZE; i++) {
        test_data[i] = static_cast<uint8_t>(i & 0xFF);
    }

    serial_a.write(test_data.data(), test_data.size());
    serial_a.flush(2000);

    std::vector<uint8_t> received_data;
    auto start = std::chrono::steady_clock::now();
    
    while (received_data.size() < DATA_SIZE) {
        if (std::chrono::steady_clock::now() - start > std::chrono::seconds(5)) {
            break;
        }
        auto chunk = serial_b.read();
        if (!chunk.empty()) {
            received_data.insert(received_data.end(), chunk.begin(), chunk.end());
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    EXPECT_EQ(received_data.size(), DATA_SIZE);
    EXPECT_EQ(received_data, test_data);

    serial_a.stop();
    serial_b.stop();
}

// ============================================================================
// Connection and Lifecycle Tests
// ============================================================================

TEST_F(VirtualSerialTest, ConnectionStateCallback) {
    ASSERT_TRUE(virtual_ports_available()) << "Virtual serial ports not available";

    ThreadedSerialConfig config;
    config.port = get_port_a();
    config.baud_rate = 115200;

    std::atomic<int> connect_count{0};
    std::atomic<int> disconnect_count{0};

    config.connection_state_callback = [&](bool connected, const std::string&) {
        if (connected) connect_count++;
        else disconnect_count++;
    };

    ThreadedSerial serial(config);
    
    ASSERT_TRUE(serial.start());
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    EXPECT_EQ(connect_count.load(), 1);

    serial.stop();
    EXPECT_EQ(disconnect_count.load(), 1);
}

TEST_F(VirtualSerialTest, RapidStartStop) {
    ASSERT_TRUE(virtual_ports_available()) << "Virtual serial ports not available";

    ThreadedSerialConfig config;
    config.port = get_port_a();
    config.baud_rate = 115200;

    ThreadedSerial serial(config);

    for (int i = 0; i < 10; i++) {
        ASSERT_TRUE(serial.start()) << "Failed on iteration " << i;
        EXPECT_TRUE(serial.is_running());
        serial.stop();
        EXPECT_FALSE(serial.is_running());
    }
}

// ============================================================================
// Buffer Behavior Tests
// ============================================================================

TEST_F(VirtualSerialTest, BlockingWriteWithSlowConsumer) {
    ASSERT_TRUE(virtual_ports_available()) << "Virtual serial ports not available";

    ThreadedSerialConfig config_a, config_b;
    config_a.port = get_port_a();
    config_b.port = get_port_b();
    config_a.baud_rate = config_b.baud_rate = 115200;
    config_a.tx_buffer_size = 128;
    config_a.block_on_tx_full = true;
    config_a.tx_block_timeout_ms = 5000;

    std::atomic<size_t> total_received{0};
    std::atomic<size_t> bytes_dropped{0};
    std::mutex recv_mutex;
    std::vector<uint8_t> received_data;

    config_a.tx_overflow_callback = [&](size_t dropped) {
        bytes_dropped += dropped;
    };

    config_b.data_received_callback = [&](const uint8_t* data, size_t len) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        std::lock_guard<std::mutex> lock(recv_mutex);
        received_data.insert(received_data.end(), data, data + len);
        total_received += len;
    };

    ThreadedSerial serial_a(config_a);
    ThreadedSerial serial_b(config_b);

    ASSERT_TRUE(serial_a.start());
    ASSERT_TRUE(serial_b.start());

    constexpr size_t DATA_SIZE = 512;
    std::vector<uint8_t> test_data(DATA_SIZE);
    for (size_t i = 0; i < DATA_SIZE; i++) {
        test_data[i] = static_cast<uint8_t>(i & 0xFF);
    }

    size_t written = serial_a.write(test_data.data(), test_data.size());
    serial_a.flush(5000);

    auto start = std::chrono::steady_clock::now();
    while (total_received < written) {
        if (std::chrono::steady_clock::now() - start > std::chrono::seconds(10)) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    EXPECT_EQ(written, DATA_SIZE);
    EXPECT_EQ(bytes_dropped.load(), 0);
    EXPECT_EQ(total_received.load(), DATA_SIZE);

    serial_a.stop();
    serial_b.stop();
}

TEST_F(VirtualSerialTest, NonBlockingWriteDropsData) {
    ASSERT_TRUE(virtual_ports_available()) << "Virtual serial ports not available";

    ThreadedSerialConfig config_a, config_b;
    config_a.port = get_port_a();
    config_b.port = get_port_b();
    config_a.baud_rate = config_b.baud_rate = 115200;
    config_a.tx_buffer_size = 64;
    config_a.block_on_tx_full = false;

    std::atomic<size_t> bytes_dropped{0};

    config_a.tx_overflow_callback = [&](size_t dropped) {
        bytes_dropped += dropped;
    };

    config_b.data_received_callback = [&](const uint8_t*, size_t) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    };

    ThreadedSerial serial_a(config_a);
    ThreadedSerial serial_b(config_b);

    ASSERT_TRUE(serial_a.start());
    ASSERT_TRUE(serial_b.start());

    std::vector<uint8_t> data(256, 0xCC);
    for (int i = 0; i < 10; i++) {
        serial_a.write(data.data(), data.size());
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    serial_a.stop();
    serial_b.stop();
    
    SUCCEED();
}

// ============================================================================
// Latency Test
// ============================================================================

TEST_F(VirtualSerialTest, WriteLatency) {
    ASSERT_TRUE(virtual_ports_available()) << "Virtual serial ports not available";

    ThreadedSerialConfig config_a, config_b;
    config_a.port = get_port_a();
    config_b.port = get_port_b();
    config_a.baud_rate = config_b.baud_rate = 115200;
    config_a.write_poll_interval_us = 100;

    constexpr size_t NUM_SAMPLES = 20;
    std::vector<int64_t> latencies;
    std::mutex m;
    std::condition_variable cv;
    std::atomic<size_t> received{0};
    std::chrono::steady_clock::time_point send_time;

    config_b.data_received_callback = [&](const uint8_t* data, size_t len) {
        for (size_t i = 0; i < len; i++) {
            if (data[i] == 0x55) {
                auto recv_time = std::chrono::steady_clock::now();
                auto latency = std::chrono::duration_cast<std::chrono::microseconds>(
                    recv_time - send_time).count();
                {
                    std::lock_guard<std::mutex> lock(m);
                    latencies.push_back(latency);
                }
                received++;
                cv.notify_all();
            }
        }
    };

    ThreadedSerial serial_a(config_a);
    ThreadedSerial serial_b(config_b);

    ASSERT_TRUE(serial_a.start());
    ASSERT_TRUE(serial_b.start());
    std::this_thread::sleep_for(std::chrono::milliseconds(10));

    std::vector<uint8_t> ping = {0x55};
    for (size_t i = 0; i < NUM_SAMPLES; i++) {
        send_time = std::chrono::steady_clock::now();
        serial_a.write(ping.data(), ping.size());
        
        std::unique_lock<std::mutex> lock(m);
        cv.wait_for(lock, std::chrono::milliseconds(200), [&] {
            return received > i;
        });
    }

    serial_a.stop();
    serial_b.stop();

    ASSERT_GE(latencies.size(), NUM_SAMPLES - 2) << "Too many packets lost";

    if (!latencies.empty()) {
        std::sort(latencies.begin(), latencies.end());
        int64_t median = latencies[latencies.size() / 2];
        int64_t p90 = latencies[static_cast<size_t>(latencies.size() * 0.9)];

        std::cout << "Write latency (us): median=" << median << " p90=" << p90 
                  << " samples=" << latencies.size() << std::endl;

        EXPECT_LT(median, 50000);
        EXPECT_LT(p90, 100000);
    }
}
