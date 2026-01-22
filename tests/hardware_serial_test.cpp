/**
 * @file hardware_serial_test.cpp
 * @brief Hardware integration tests using two FTDI-TTL USB converters
 *
 * This test suite requires two FTDI-TTL USB serial adapters connected:
 * - TX of adapter A -> RX of adapter B
 * - RX of adapter A -> TX of adapter B  
 * - GND connected between both
 *
 * Configuration via environment variables:
 *   FTDI_PORT_A - First serial port (e.g., /dev/tty.usbserial-A)
 *   FTDI_PORT_B - Second serial port (e.g., /dev/tty.usbserial-B)
 *
 * Tests both callback-based and polling-based (read()) data reception.
 *
 * Run with: ./hardware_serial_test
 * Or: FTDI_PORT_A=/dev/tty.usbserial-A FTDI_PORT_B=/dev/tty.usbserial-B ./hardware_serial_test
 */

#include <gtest/gtest.h>
#include <threaded_serial/threaded_serial.hpp>
#include <threaded_serial/config.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <numeric>
#include <random>
#include <thread>
#include <vector>

using namespace threaded_serial;

namespace {

/**
 * @brief Find available FTDI/USB serial devices
 */
std::vector<std::string> find_serial_devices() {
    std::vector<std::string> devices;
    
    // macOS FTDI devices
    for (const auto& entry : std::filesystem::directory_iterator("/dev")) {
        std::string name = entry.path().filename().string();
        if (name.find("tty.usbserial") != std::string::npos ||
            name.find("cu.usbserial") != std::string::npos) {
            devices.push_back(entry.path().string());
        }
    }
    
    // Linux USB serial devices
    for (const auto& entry : std::filesystem::directory_iterator("/dev")) {
        std::string name = entry.path().filename().string();
        if (name.find("ttyUSB") != std::string::npos ||
            name.find("ttyACM") != std::string::npos) {
            devices.push_back(entry.path().string());
        }
    }
    
    std::sort(devices.begin(), devices.end());
    return devices;
}

} // anonymous namespace

/**
 * @brief Test fixture for hardware serial tests with two FTDI adapters
 */
class HardwareSerialTest : public ::testing::Test {
protected:
    std::string port_a_;
    std::string port_b_;
    
    void SetUp() override {
        // Try environment variables first
        const char* env_a = std::getenv("FTDI_PORT_A");
        const char* env_b = std::getenv("FTDI_PORT_B");
        
        if (env_a && env_b) {
            port_a_ = env_a;
            port_b_ = env_b;
        } else {
            // Auto-detect devices
            auto devices = find_serial_devices();
            if (devices.size() >= 2) {
                port_a_ = devices[0];
                port_b_ = devices[1];
            }
        }
        
        // Drain any leftover data from previous tests or examples
        if (hardware_available()) {
            drain_serial_buffers();
        }
    }
    
    /**
     * @brief Drain any leftover data from serial buffers
     */
    void drain_serial_buffers() {
        ThreadedSerialConfig drain_a, drain_b;
        drain_a.port = port_a_;
        drain_b.port = port_b_;
        drain_a.baud_rate = drain_b.baud_rate = 115200;
        drain_a.read_timeout_ms = drain_b.read_timeout_ms = 50;
        
        ThreadedSerial serial_a(drain_a);
        ThreadedSerial serial_b(drain_b);
        
        if (serial_a.start() && serial_b.start()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            // Read and discard any data
            serial_a.read();
            serial_b.read();
            serial_a.stop();
            serial_b.stop();
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    }
    
    bool hardware_available() const {
        if (port_a_.empty() || port_b_.empty()) {
            return false;
        }
        return std::filesystem::exists(port_a_) && std::filesystem::exists(port_b_);
    }
    
    std::string skip_message() const {
        return "Two FTDI-TTL USB adapters required. Set FTDI_PORT_A and FTDI_PORT_B "
               "environment variables, or connect two adapters for auto-detection. "
               "Wire: TX(A)->RX(B), TX(B)->RX(A), GND-GND";
    }
    
    /**
     * @brief Create a configured serial port pair
     */
    std::pair<ThreadedSerial, ThreadedSerial> create_serial_pair(uint32_t baud_rate = 115200) {
        ThreadedSerialConfig config_a, config_b;
        config_a.port = port_a_;
        config_b.port = port_b_;
        config_a.baud_rate = config_b.baud_rate = baud_rate;
        config_a.rx_buffer_size = config_b.rx_buffer_size = 8192;
        config_a.tx_buffer_size = config_b.tx_buffer_size = 8192;
        
        return {ThreadedSerial(config_a), ThreadedSerial(config_b)};
    }
};

// ============================================================================
// Basic Communication Tests (Callback-based)
// ============================================================================

TEST_F(HardwareSerialTest, BasicTransmitReceiveWithCallback) {
    if (!hardware_available()) {
        GTEST_SKIP() << skip_message();
    }

    auto [serial_a, serial_b] = create_serial_pair(115200);
    
    std::vector<uint8_t> received_data;
    std::mutex received_mutex;
    std::condition_variable received_cv;

    serial_b.set_data_received_callback([&](const uint8_t* data, size_t len) {
        std::lock_guard<std::mutex> lock(received_mutex);
        received_data.insert(received_data.end(), data, data + len);
        received_cv.notify_all();
    });

    ASSERT_TRUE(serial_a.start()) << "Failed to open " << port_a_ << ": " << serial_a.get_last_error();
    ASSERT_TRUE(serial_b.start()) << "Failed to open " << port_b_ << ": " << serial_b.get_last_error();
    
    // Allow ports to initialize
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Send test data
    std::vector<uint8_t> test_data = {0x01, 0x02, 0x03, 0x04, 0x05, 0xAA, 0xBB, 0xCC};
    serial_a.write(test_data.data(), test_data.size());
    serial_a.flush(1000);

    // Wait for data
    {
        std::unique_lock<std::mutex> lock(received_mutex);
        ASSERT_TRUE(received_cv.wait_for(lock, std::chrono::seconds(2), [&] {
            return received_data.size() >= test_data.size();
        })) << "Timeout waiting for data";
    }

    EXPECT_EQ(received_data, test_data);

    serial_a.stop();
    serial_b.stop();
}

TEST_F(HardwareSerialTest, BidirectionalWithCallback) {
    if (!hardware_available()) {
        GTEST_SKIP() << skip_message();
    }

    auto [serial_a, serial_b] = create_serial_pair(115200);

    std::vector<uint8_t> received_at_a, received_at_b;
    std::mutex mutex_a, mutex_b;
    std::condition_variable cv_a, cv_b;

    serial_a.set_data_received_callback([&](const uint8_t* data, size_t len) {
        std::lock_guard<std::mutex> lock(mutex_a);
        received_at_a.insert(received_at_a.end(), data, data + len);
        cv_a.notify_all();
    });

    serial_b.set_data_received_callback([&](const uint8_t* data, size_t len) {
        std::lock_guard<std::mutex> lock(mutex_b);
        received_at_b.insert(received_at_b.end(), data, data + len);
        cv_b.notify_all();
    });

    ASSERT_TRUE(serial_a.start());
    ASSERT_TRUE(serial_b.start());
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Send data in both directions simultaneously
    std::vector<uint8_t> msg_a_to_b = {'F', 'R', 'O', 'M', '_', 'A'};
    std::vector<uint8_t> msg_b_to_a = {'F', 'R', 'O', 'M', '_', 'B'};

    serial_a.write(msg_a_to_b.data(), msg_a_to_b.size());
    serial_b.write(msg_b_to_a.data(), msg_b_to_a.size());

    // Wait for both directions
    {
        std::unique_lock<std::mutex> lock(mutex_b);
        ASSERT_TRUE(cv_b.wait_for(lock, std::chrono::seconds(2), [&] {
            return received_at_b.size() >= msg_a_to_b.size();
        }));
    }
    {
        std::unique_lock<std::mutex> lock(mutex_a);
        ASSERT_TRUE(cv_a.wait_for(lock, std::chrono::seconds(2), [&] {
            return received_at_a.size() >= msg_b_to_a.size();
        }));
    }

    EXPECT_EQ(received_at_b, msg_a_to_b);
    EXPECT_EQ(received_at_a, msg_b_to_a);

    serial_a.stop();
    serial_b.stop();
}

// ============================================================================
// Multi-Baud Rate Tests
// ============================================================================

class BaudRateTest : public HardwareSerialTest,
                     public ::testing::WithParamInterface<uint32_t> {};

TEST_P(BaudRateTest, TransmitAtBaudRate) {
    if (!hardware_available()) {
        GTEST_SKIP() << skip_message();
    }

    uint32_t baud_rate = GetParam();
    
    ThreadedSerialConfig config_a, config_b;
    config_a.port = port_a_;
    config_b.port = port_b_;
    config_a.baud_rate = config_b.baud_rate = baud_rate;
    // Use default buffer sizes and non-blocking to detect real issues
    
    ThreadedSerial serial_a(config_a);
    ThreadedSerial serial_b(config_b);
    
    std::vector<uint8_t> received_data;
    std::mutex received_mutex;
    std::condition_variable received_cv;

    serial_b.set_data_received_callback([&](const uint8_t* data, size_t len) {
        std::lock_guard<std::mutex> lock(received_mutex);
        received_data.insert(received_data.end(), data, data + len);
        received_cv.notify_all();
    });

    ASSERT_TRUE(serial_a.start()) << "Failed at baud " << baud_rate;
    ASSERT_TRUE(serial_b.start()) << "Failed at baud " << baud_rate;
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Use larger test payload (1KB) to properly exercise the baud rate
    // Small payloads (8 bytes) transfer too quickly to detect timing issues
    constexpr size_t DATA_SIZE = 1024;
    std::vector<uint8_t> test_data(DATA_SIZE);
    for (size_t i = 0; i < DATA_SIZE; i++) {
        // Pattern includes all byte values to detect framing/parity issues
        test_data[i] = static_cast<uint8_t>((i * 7 + 0x55) & 0xFF);
    }
    
    auto start = std::chrono::steady_clock::now();
    size_t written = serial_a.write(test_data.data(), test_data.size());
    
    // Check if all data was accepted into TX buffer
    if (written < test_data.size()) {
        std::cout << "WARNING: Only wrote " << written << "/" << DATA_SIZE 
                  << " bytes at baud " << baud_rate << " (TX buffer full)" << std::endl;
    }
    
    serial_a.flush(30000);

    // Calculate expected transfer time with generous margin
    // At 8N1: 10 bits per byte (start + 8 data + stop)
    double bits_to_send = DATA_SIZE * 10.0;
    double expected_time_ms = (bits_to_send / baud_rate) * 1000.0;
    // Allow 5x margin for OS scheduling, USB latency, etc.
    auto timeout = std::chrono::milliseconds(static_cast<int>(expected_time_ms * 5) + 2000);

    {
        std::unique_lock<std::mutex> lock(received_mutex);
        ASSERT_TRUE(received_cv.wait_for(lock, timeout, [&] {
            return received_data.size() >= test_data.size();
        })) << "Timeout at baud rate " << baud_rate 
            << " (expected ~" << expected_time_ms << "ms for " << DATA_SIZE << " bytes)";
    }
    
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start).count();
    
    // Log timing for analysis
    double actual_throughput = (DATA_SIZE * 1000.0) / elapsed;
    double theoretical_max = baud_rate / 10.0; // bytes/sec at 8N1
    double efficiency = (actual_throughput / theoretical_max) * 100.0;
    
    std::cout << "Baud " << baud_rate << ": " << DATA_SIZE << " bytes in " << elapsed << "ms "
              << "(" << actual_throughput << " B/s, " << efficiency << "% efficiency)" << std::endl;

    // Verify data integrity - check for drops
    if (received_data.size() < written) {
        std::cout << "DATA LOSS at baud " << baud_rate << ": sent " << written 
                  << " bytes, received " << received_data.size() << " bytes (" 
                  << (written - received_data.size()) << " dropped)" << std::endl;
    }
    
    ASSERT_EQ(received_data.size(), written) 
        << "Data loss at baud " << baud_rate << " - sent " << written 
        << ", received " << received_data.size();
    
    // Only compare the bytes that were actually sent
    std::vector<uint8_t> expected(test_data.begin(), test_data.begin() + written);
    EXPECT_EQ(received_data, expected) << "Data corruption at baud " << baud_rate;
    
    // Sanity check: transfer shouldn't be impossibly fast (would indicate wrong baud rate)
    // At correct baud, efficiency should be < 100% due to overhead
    // If efficiency > 150%, something is wrong (likely fell back to higher baud)
    if (baud_rate <= 115200) {
        EXPECT_LT(efficiency, 150.0) 
            << "Transfer too fast at baud " << baud_rate 
            << " - possible baud rate mismatch";
    }

    serial_a.stop();
    serial_b.stop();
}

/**
 * @brief Test sustained streaming transfer at each baud rate
 * 
 * Simulates realistic application: writes data in small chunks continuously
 * while receiver processes incoming data. Total transfer exceeds buffer size
 * to stress the streaming capability.
 */
TEST_P(BaudRateTest, SustainedTransferAtBaudRate) {
    if (!hardware_available()) {
        GTEST_SKIP() << skip_message();
    }

    uint32_t baud_rate = GetParam();
    
    ThreadedSerialConfig config_a, config_b;
    config_a.port = port_a_;
    config_b.port = port_b_;
    config_a.baud_rate = config_b.baud_rate = baud_rate;
    // Use default buffer sizes (4096) - we'll transfer more than this
    
    ThreadedSerial serial_a(config_a);
    ThreadedSerial serial_b(config_b);
    
    // Total transfer: 8KB (2x default buffer size of 4096)
    constexpr size_t TOTAL_SIZE = 8192;
    
    // Pre-allocate receive buffer to avoid reallocation in callback
    std::vector<uint8_t> received_data;
    received_data.reserve(TOTAL_SIZE);
    std::mutex received_mutex;
    std::atomic<size_t> total_received{0};

    // Callback with mutex - realistic application pattern
    // Note: When callback is set, data goes directly to callback (ring buffer bypassed)
    serial_b.set_data_received_callback([&](const uint8_t* data, size_t len) {
        std::lock_guard<std::mutex> lock(received_mutex);
        received_data.insert(received_data.end(), data, data + len);
        total_received += len;
    });

    ASSERT_TRUE(serial_a.start()) << "Failed at baud " << baud_rate;
    ASSERT_TRUE(serial_b.start()) << "Failed at baud " << baud_rate;
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Written in 64-byte chunks to simulate realistic streaming
    constexpr size_t CHUNK_SIZE = 64;
    constexpr size_t NUM_CHUNKS = TOTAL_SIZE / CHUNK_SIZE;
    
    // Prepare all data upfront with sequential pattern for integrity check
    std::vector<uint8_t> test_data(TOTAL_SIZE);
    for (size_t i = 0; i < TOTAL_SIZE; i++) {
        test_data[i] = static_cast<uint8_t>(i & 0xFF);
    }
    
    auto start = std::chrono::steady_clock::now();
    size_t total_written = 0;
    size_t chunks_dropped = 0;
    
    // Write in chunks, pacing to avoid overwhelming TX buffer
    for (size_t chunk = 0; chunk < NUM_CHUNKS; chunk++) {
        const uint8_t* chunk_ptr = test_data.data() + (chunk * CHUNK_SIZE);
        size_t written = serial_a.write(chunk_ptr, CHUNK_SIZE);
        total_written += written;
        
        if (written < CHUNK_SIZE) {
            chunks_dropped++;
        }
        
        // Small delay between chunks - simulates real application pacing
        // Adjust based on baud rate to maintain ~80% line utilization
        double bytes_per_ms = baud_rate / 10000.0; // bits/s -> bytes/ms at 8N1
        int delay_us = static_cast<int>((CHUNK_SIZE / bytes_per_ms) * 200); // 20% idle time
        delay_us = std::max(100, std::min(delay_us, 10000)); // Clamp 0.1-10ms
        std::this_thread::sleep_for(std::chrono::microseconds(delay_us));
    }
    
    // Flush remaining data
    serial_a.flush(60000);
    
    // Calculate timeout based on baud rate
    double bits_to_send = TOTAL_SIZE * 10.0;
    double expected_time_ms = (bits_to_send / baud_rate) * 1000.0;
    int timeout_ms = static_cast<int>(expected_time_ms * 3) + 5000;
    
    // Wait for all data to arrive
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (total_received < total_written && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start).count();

    // Report statistics
    std::cout << "Baud " << baud_rate << " sustained: wrote " << total_written 
              << "/" << TOTAL_SIZE << " bytes in " << NUM_CHUNKS << " chunks";
    if (chunks_dropped > 0) {
        std::cout << " (" << chunks_dropped << " chunks partially dropped)";
    }
    std::cout << std::endl;

    // Check for data loss (callback should receive everything even if ring buffer overflows)
    if (total_received.load() < total_written) {
        std::cout << "DATA LOSS at baud " << baud_rate << ": sent " << total_written 
                  << " bytes, received " << total_received << " bytes ("
                  << (total_written - total_received) << " lost)" << std::endl;
    }
    
    EXPECT_EQ(total_received.load(), total_written) 
        << "Data loss at baud " << baud_rate 
        << " (sent " << total_written << ", received " << total_received << " bytes)";

    // Stop serial before accessing received_data without lock
    serial_a.stop();
    serial_b.stop();

    // Verify data integrity for received bytes (serial stopped, safe to access)
    if (received_data.size() == total_written) {
        size_t errors = 0;
        for (size_t i = 0; i < total_written && errors < 10; i++) {
            if (received_data[i] != static_cast<uint8_t>(i & 0xFF)) {
                errors++;
                std::cout << "Corruption at byte " << i << ": expected " 
                          << (i & 0xFF) << " got " << static_cast<int>(received_data[i]) << std::endl;
            }
        }
        EXPECT_EQ(errors, 0) << "Data corruption in sustained transfer at baud " << baud_rate;
    }
    
    double throughput = (total_received * 1000.0) / elapsed;
    double theoretical_max = baud_rate / 10.0;
    double efficiency = (throughput / theoretical_max) * 100.0;
    std::cout << "  -> " << total_received << " bytes in " << elapsed << "ms (" 
              << throughput << " B/s, " << efficiency << "% efficiency)" << std::endl;
}

INSTANTIATE_TEST_SUITE_P(
    StandardBaudRates,
    BaudRateTest,
    ::testing::Values(9600, 19200, 38400, 57600, 115200, 230400, 460800, 921600),
    [](const ::testing::TestParamInfo<uint32_t>& info) {
        return "Baud_" + std::to_string(info.param);
    }
);

// Non-standard baud rates - common in embedded systems, GPS modules, etc.
// Note: Support depends on hardware/driver capabilities
INSTANTIATE_TEST_SUITE_P(
    NonStandardBaudRates,
    BaudRateTest,
    ::testing::Values(
        250000,   // Common in 3D printers (Marlin firmware)
        500000,   // High-speed embedded
        1000000,  // 1 Mbps - USB-serial adapters often support this
        1500000,  // 1.5 Mbps
        2000000,  // 2 Mbps - FTDI adapters typically support up to 3 Mbps
        3000000   // 3 Mbps - Maximum for most FTDI chips
    ),
    [](const ::testing::TestParamInfo<uint32_t>& info) {
        return "Baud_" + std::to_string(info.param);
    }
);

// ============================================================================
// Data Integrity Tests  
// ============================================================================

TEST_F(HardwareSerialTest, LargeDataTransferIntegrity) {
    if (!hardware_available()) {
        GTEST_SKIP() << skip_message();
    }

    ThreadedSerialConfig config_a, config_b;
    config_a.port = port_a_;
    config_b.port = port_b_;
    config_a.baud_rate = config_b.baud_rate = 115200;
    config_a.tx_buffer_size = 16384;
    config_b.rx_buffer_size = 16384;
    config_a.block_on_tx_full = true;
    config_a.tx_block_timeout_ms = 10000;

    ThreadedSerial serial_a(config_a);
    ThreadedSerial serial_b(config_b);

    std::vector<uint8_t> received_data;
    std::mutex received_mutex;
    std::atomic<size_t> total_received{0};

    serial_b.set_data_received_callback([&](const uint8_t* data, size_t len) {
        std::lock_guard<std::mutex> lock(received_mutex);
        received_data.insert(received_data.end(), data, data + len);
        total_received += len;
    });

    ASSERT_TRUE(serial_a.start());
    ASSERT_TRUE(serial_b.start());
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Generate test data with known pattern
    constexpr size_t DATA_SIZE = 8192;
    std::vector<uint8_t> test_data(DATA_SIZE);
    for (size_t i = 0; i < DATA_SIZE; i++) {
        test_data[i] = static_cast<uint8_t>(i & 0xFF);
    }

    // Send data
    auto start = std::chrono::steady_clock::now();
    size_t written = serial_a.write(test_data.data(), test_data.size());
    serial_a.flush(10000);
    
    EXPECT_EQ(written, DATA_SIZE) << "Should write all data with blocking enabled";

    // Wait for all data
    while (total_received < DATA_SIZE) {
        if (std::chrono::steady_clock::now() - start > std::chrono::seconds(15)) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start).count();
    
    std::cout << "Transferred " << total_received << " bytes in " << elapsed << "ms" << std::endl;
    std::cout << "Throughput: " << (total_received * 1000.0 / elapsed) << " bytes/sec" << std::endl;

    EXPECT_EQ(total_received.load(), DATA_SIZE);

    // Verify data integrity
    {
        std::lock_guard<std::mutex> lock(received_mutex);
        ASSERT_EQ(received_data.size(), DATA_SIZE);
        size_t errors = 0;
        for (size_t i = 0; i < DATA_SIZE; i++) {
            if (received_data[i] != static_cast<uint8_t>(i & 0xFF)) {
                errors++;
                if (errors <= 10) {
                    std::cout << "Corruption at index " << i << ": expected " 
                              << (i & 0xFF) << " got " << static_cast<int>(received_data[i]) << std::endl;
                }
            }
        }
        EXPECT_EQ(errors, 0) << "Data corruption detected";
    }

    serial_a.stop();
    serial_b.stop();
}

TEST_F(HardwareSerialTest, RandomDataPatterns) {
    if (!hardware_available()) {
        GTEST_SKIP() << skip_message();
    }

    auto [serial_a, serial_b] = create_serial_pair(115200);

    std::vector<uint8_t> received_data;
    std::mutex received_mutex;
    std::condition_variable received_cv;

    serial_b.set_data_received_callback([&](const uint8_t* data, size_t len) {
        std::lock_guard<std::mutex> lock(received_mutex);
        received_data.insert(received_data.end(), data, data + len);
        received_cv.notify_all();
    });

    ASSERT_TRUE(serial_a.start());
    ASSERT_TRUE(serial_b.start());
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Generate random data
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<> dist(0, 255);
    
    constexpr size_t DATA_SIZE = 1024;
    std::vector<uint8_t> test_data(DATA_SIZE);
    for (auto& byte : test_data) {
        byte = static_cast<uint8_t>(dist(gen));
    }

    serial_a.write(test_data.data(), test_data.size());
    serial_a.flush(5000);

    {
        std::unique_lock<std::mutex> lock(received_mutex);
        ASSERT_TRUE(received_cv.wait_for(lock, std::chrono::seconds(5), [&] {
            return received_data.size() >= DATA_SIZE;
        }));
    }

    EXPECT_EQ(received_data, test_data);

    serial_a.stop();
    serial_b.stop();
}

// ============================================================================
// Stress Tests
// ============================================================================

TEST_F(HardwareSerialTest, RapidSmallMessages) {
    if (!hardware_available()) {
        GTEST_SKIP() << skip_message();
    }

    auto [serial_a, serial_b] = create_serial_pair(115200);

    std::atomic<size_t> messages_received{0};
    std::atomic<size_t> bytes_received{0};

    serial_b.set_data_received_callback([&](const uint8_t*, size_t len) {
        bytes_received += len;
        // Count newlines as message delimiters
        messages_received++;
    });

    ASSERT_TRUE(serial_a.start());
    ASSERT_TRUE(serial_b.start());
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    constexpr int NUM_MESSAGES = 100;
    constexpr size_t EXPECTED_BYTES = NUM_MESSAGES * 6; // "TEST\r\n" = 6 bytes

    auto start = std::chrono::steady_clock::now();
    
    for (int i = 0; i < NUM_MESSAGES; i++) {
        serial_a.write("TEST\r\n");
    }
    serial_a.flush(5000);

    // Wait for all bytes
    while (bytes_received < EXPECTED_BYTES) {
        if (std::chrono::steady_clock::now() - start > std::chrono::seconds(10)) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start).count();

    std::cout << "Sent " << NUM_MESSAGES << " messages in " << elapsed << "ms" << std::endl;
    std::cout << "Rate: " << (NUM_MESSAGES * 1000.0 / elapsed) << " messages/sec" << std::endl;

    EXPECT_GE(bytes_received.load(), EXPECTED_BYTES);

    serial_a.stop();
    serial_b.stop();
}

TEST_F(HardwareSerialTest, EchoLoopback) {
    if (!hardware_available()) {
        GTEST_SKIP() << skip_message();
    }

    ThreadedSerialConfig config_a, config_b;
    config_a.port = port_a_;
    config_b.port = port_b_;
    config_a.baud_rate = config_b.baud_rate = 115200;

    ThreadedSerial serial_a(config_a);
    ThreadedSerial serial_b(config_b);

    std::vector<uint8_t> echoed_data;
    std::mutex echo_mutex;
    std::condition_variable echo_cv;

    // B echoes everything back
    serial_b.set_data_received_callback([&serial_b](const uint8_t* data, size_t len) {
        serial_b.write(data, len);
    });

    // A collects the echoes
    serial_a.set_data_received_callback([&](const uint8_t* data, size_t len) {
        std::lock_guard<std::mutex> lock(echo_mutex);
        echoed_data.insert(echoed_data.end(), data, data + len);
        echo_cv.notify_all();
    });

    ASSERT_TRUE(serial_a.start());
    ASSERT_TRUE(serial_b.start());
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    std::vector<uint8_t> test_data = {'E', 'C', 'H', 'O', '_', 'T', 'E', 'S', 'T'};
    serial_a.write(test_data.data(), test_data.size());

    {
        std::unique_lock<std::mutex> lock(echo_mutex);
        ASSERT_TRUE(echo_cv.wait_for(lock, std::chrono::seconds(3), [&] {
            return echoed_data.size() >= test_data.size();
        })) << "Echo timeout";
    }

    EXPECT_EQ(echoed_data, test_data) << "Echo data mismatch";

    serial_a.stop();
    serial_b.stop();
}

TEST_F(HardwareSerialTest, LatencyMeasurement) {
    if (!hardware_available()) {
        GTEST_SKIP() << skip_message();
    }

    ThreadedSerialConfig config_a, config_b;
    config_a.port = port_a_;
    config_b.port = port_b_;
    config_a.baud_rate = config_b.baud_rate = 115200;

    ThreadedSerial serial_a(config_a);
    ThreadedSerial serial_b(config_b);

    std::mutex latency_mutex;
    std::condition_variable latency_cv;
    bool received = false;

    // B echoes immediately
    serial_b.set_data_received_callback([&serial_b](const uint8_t* data, size_t len) {
        serial_b.write(data, len);
    });

    // A signals when echo received
    serial_a.set_data_received_callback([&](const uint8_t*, size_t) {
        std::lock_guard<std::mutex> lock(latency_mutex);
        received = true;
        latency_cv.notify_all();
    });

    ASSERT_TRUE(serial_a.start());
    ASSERT_TRUE(serial_b.start());
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    constexpr int NUM_SAMPLES = 50;
    std::vector<int64_t> latencies;
    latencies.reserve(NUM_SAMPLES);

    for (int i = 0; i < NUM_SAMPLES; i++) {
        received = false;
        
        auto start = std::chrono::high_resolution_clock::now();
        serial_a.write(static_cast<uint8_t>(i));
        
        {
            std::unique_lock<std::mutex> lock(latency_mutex);
            latency_cv.wait_for(lock, std::chrono::milliseconds(100), [&] { return received; });
        }
        
        auto end = std::chrono::high_resolution_clock::now();
        if (received) {
            latencies.push_back(
                std::chrono::duration_cast<std::chrono::microseconds>(end - start).count());
        }
        
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    if (!latencies.empty()) {
        std::sort(latencies.begin(), latencies.end());
        int64_t min = latencies.front();
        int64_t max = latencies.back();
        int64_t median = latencies[latencies.size() / 2];
        int64_t sum = std::accumulate(latencies.begin(), latencies.end(), int64_t(0));
        int64_t avg = sum / latencies.size();

        std::cout << "\nRound-trip latency (" << latencies.size() << " samples):" << std::endl;
        std::cout << "  Min:    " << min << " µs" << std::endl;
        std::cout << "  Max:    " << max << " µs" << std::endl;
        std::cout << "  Median: " << median << " µs" << std::endl;
        std::cout << "  Avg:    " << avg << " µs" << std::endl;
        
        // Basic sanity check - round trip should be under 50ms at 115200 baud
        EXPECT_LT(median, 50000) << "Latency seems too high";
    }

    serial_a.stop();
    serial_b.stop();
    
    EXPECT_GT(latencies.size(), NUM_SAMPLES / 2) << "Too many dropped packets";
}

// ============================================================================
// Connection Tests
// ============================================================================

TEST_F(HardwareSerialTest, ConnectionCallbacks) {
    if (!hardware_available()) {
        GTEST_SKIP() << skip_message();
    }

    ThreadedSerialConfig config;
    config.port = port_a_;
    config.baud_rate = 115200;

    std::atomic<int> connect_count{0};
    std::atomic<int> disconnect_count{0};

    config.connection_state_callback = [&](bool connected, const std::string&) {
        if (connected) connect_count++;
        else disconnect_count++;
    };

    ThreadedSerial serial(config);
    
    ASSERT_TRUE(serial.start());
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_EQ(connect_count.load(), 1);
    EXPECT_EQ(disconnect_count.load(), 0);

    serial.stop();
    EXPECT_EQ(connect_count.load(), 1);
    EXPECT_EQ(disconnect_count.load(), 1);
}

TEST_F(HardwareSerialTest, RapidReconnect) {
    if (!hardware_available()) {
        GTEST_SKIP() << skip_message();
    }

    ThreadedSerialConfig config;
    config.port = port_a_;
    config.baud_rate = 115200;

    ThreadedSerial serial(config);

    for (int i = 0; i < 5; i++) {
        ASSERT_TRUE(serial.start()) << "Start failed on iteration " << i;
        EXPECT_TRUE(serial.is_running());
        
        // Quick operation
        serial.write("TEST");
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        
        serial.stop();
        EXPECT_FALSE(serial.is_running());
    }
}

// ============================================================================
// Status and Statistics Tests
// ============================================================================

TEST_F(HardwareSerialTest, StatusCounters) {
    if (!hardware_available()) {
        GTEST_SKIP() << skip_message();
    }

    auto [serial_a, serial_b] = create_serial_pair(115200);

    ASSERT_TRUE(serial_a.start());
    ASSERT_TRUE(serial_b.start());
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Send some data
    std::vector<uint8_t> test_data(256, 0x42);
    serial_a.write(test_data.data(), test_data.size());
    serial_a.flush(1000);
    
    std::this_thread::sleep_for(std::chrono::milliseconds(500));

    auto status_a = serial_a.get_status();
    auto status_b = serial_b.get_status();

    std::cout << "\nStatus A (sender):" << std::endl;
    std::cout << "  TX bytes: " << status_a.bytes_transmitted << std::endl;
    std::cout << "  RX bytes: " << status_a.bytes_received << std::endl;
    std::cout << "  Connected: " << status_a.is_connected << std::endl;

    std::cout << "Status B (receiver):" << std::endl;
    std::cout << "  TX bytes: " << status_b.bytes_transmitted << std::endl;
    std::cout << "  RX bytes: " << status_b.bytes_received << std::endl;
    std::cout << "  Connected: " << status_b.is_connected << std::endl;

    EXPECT_GE(status_a.bytes_transmitted, 256);
    EXPECT_GE(status_b.bytes_received, 256);
    EXPECT_TRUE(status_a.is_connected);
    EXPECT_TRUE(status_b.is_connected);

    serial_a.stop();
    serial_b.stop();
}

// ============================================================================
// Polling-based Reception Tests (using read() method)
// ============================================================================

TEST_F(HardwareSerialTest, BasicTransmitReceiveWithPolling) {
    if (!hardware_available()) {
        GTEST_SKIP() << skip_message();
    }

    auto [serial_a, serial_b] = create_serial_pair(115200);

    ASSERT_TRUE(serial_a.start()) << "Failed to open " << port_a_ << ": " << serial_a.get_last_error();
    ASSERT_TRUE(serial_b.start()) << "Failed to open " << port_b_ << ": " << serial_b.get_last_error();
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Send test data
    std::vector<uint8_t> test_data = {0x01, 0x02, 0x03, 0x04, 0x05, 0xAA, 0xBB, 0xCC};
    serial_a.write(test_data.data(), test_data.size());
    serial_a.flush(1000);

    // Poll for data using read()
    std::vector<uint8_t> received_data;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    
    while (received_data.size() < test_data.size() && 
           std::chrono::steady_clock::now() < deadline) {
        auto chunk = serial_b.read();
        if (!chunk.empty()) {
            received_data.insert(received_data.end(), chunk.begin(), chunk.end());
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }

    EXPECT_EQ(received_data, test_data) << "Data mismatch using polling";

    serial_a.stop();
    serial_b.stop();
}

TEST_F(HardwareSerialTest, ReadBytePolling) {
    if (!hardware_available()) {
        GTEST_SKIP() << skip_message();
    }

    auto [serial_a, serial_b] = create_serial_pair(115200);

    ASSERT_TRUE(serial_a.start());
    ASSERT_TRUE(serial_b.start());
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Send a few bytes
    std::vector<uint8_t> test_data = {0xDE, 0xAD, 0xBE, 0xEF};
    serial_a.write(test_data.data(), test_data.size());
    serial_a.flush(1000);

    // Read byte by byte using read_byte()
    std::vector<uint8_t> received_data;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    
    while (received_data.size() < test_data.size() && 
           std::chrono::steady_clock::now() < deadline) {
        auto byte_opt = serial_b.read_byte();
        if (byte_opt.has_value()) {
            received_data.push_back(byte_opt.value());
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }

    EXPECT_EQ(received_data, test_data) << "Byte-by-byte read failed";

    serial_a.stop();
    serial_b.stop();
}

TEST_F(HardwareSerialTest, AvailableBytes) {
    if (!hardware_available()) {
        GTEST_SKIP() << skip_message();
    }

    auto [serial_a, serial_b] = create_serial_pair(115200);

    ASSERT_TRUE(serial_a.start());
    ASSERT_TRUE(serial_b.start());
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Initially no data should be available
    EXPECT_EQ(serial_b.available(), 0u);

    // Send data
    std::vector<uint8_t> test_data(100, 0x55);
    serial_a.write(test_data.data(), test_data.size());
    serial_a.flush(1000);

    // Wait for data to arrive
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (serial_b.available() < test_data.size() && 
           std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    EXPECT_EQ(serial_b.available(), test_data.size()) << "available() should report correct byte count";

    // Read partial data
    auto partial = serial_b.read(50);
    EXPECT_EQ(partial.size(), 50u);
    EXPECT_EQ(serial_b.available(), 50u) << "available() should update after partial read";

    serial_a.stop();
    serial_b.stop();
}

TEST_F(HardwareSerialTest, BidirectionalWithPolling) {
    if (!hardware_available()) {
        GTEST_SKIP() << skip_message();
    }

    auto [serial_a, serial_b] = create_serial_pair(115200);

    ASSERT_TRUE(serial_a.start());
    ASSERT_TRUE(serial_b.start());
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Send data in both directions
    std::vector<uint8_t> msg_a_to_b = {'F', 'R', 'O', 'M', '_', 'A'};
    std::vector<uint8_t> msg_b_to_a = {'F', 'R', 'O', 'M', '_', 'B'};

    serial_a.write(msg_a_to_b.data(), msg_a_to_b.size());
    serial_b.write(msg_b_to_a.data(), msg_b_to_a.size());
    serial_a.flush(1000);
    serial_b.flush(1000);

    // Poll both directions
    std::vector<uint8_t> received_at_a, received_at_b;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    
    while ((received_at_a.size() < msg_b_to_a.size() || 
            received_at_b.size() < msg_a_to_b.size()) &&
           std::chrono::steady_clock::now() < deadline) {
        auto chunk_a = serial_a.read();
        auto chunk_b = serial_b.read();
        if (!chunk_a.empty()) {
            received_at_a.insert(received_at_a.end(), chunk_a.begin(), chunk_a.end());
        }
        if (!chunk_b.empty()) {
            received_at_b.insert(received_at_b.end(), chunk_b.begin(), chunk_b.end());
        }
        if (chunk_a.empty() && chunk_b.empty()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }

    EXPECT_EQ(received_at_b, msg_a_to_b);
    EXPECT_EQ(received_at_a, msg_b_to_a);

    serial_a.stop();
    serial_b.stop();
}

TEST_F(HardwareSerialTest, LargeDataWithPolling) {
    if (!hardware_available()) {
        GTEST_SKIP() << skip_message();
    }

    auto [serial_a, serial_b] = create_serial_pair(115200);

    ASSERT_TRUE(serial_a.start());
    ASSERT_TRUE(serial_b.start());
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Generate large test data (4KB)
    std::vector<uint8_t> test_data(4096);
    std::iota(test_data.begin(), test_data.end(), 0);

    serial_a.write(test_data.data(), test_data.size());
    serial_a.flush(5000);

    // Poll until all data received
    std::vector<uint8_t> received_data;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    
    while (received_data.size() < test_data.size() && 
           std::chrono::steady_clock::now() < deadline) {
        auto chunk = serial_b.read();
        if (!chunk.empty()) {
            received_data.insert(received_data.end(), chunk.begin(), chunk.end());
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }

    EXPECT_EQ(received_data.size(), test_data.size()) << "Size mismatch in large polling transfer";
    EXPECT_EQ(received_data, test_data) << "Data corruption in large polling transfer";

    serial_a.stop();
    serial_b.stop();
}

// ============================================================================
// Main
// ============================================================================

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    
    std::cout << "\n=== Hardware Serial Test ===" << std::endl;
    std::cout << "Requires two FTDI-TTL USB adapters wired for loopback:" << std::endl;
    std::cout << "  TX(A) -> RX(B)" << std::endl;
    std::cout << "  TX(B) -> RX(A)" << std::endl;
    std::cout << "  GND   -> GND" << std::endl;
    std::cout << "\nSet FTDI_PORT_A and FTDI_PORT_B environment variables," << std::endl;
    std::cout << "or let auto-detection find connected devices.\n" << std::endl;
    
    auto devices = find_serial_devices();
    if (!devices.empty()) {
        std::cout << "Detected serial devices:" << std::endl;
        for (const auto& dev : devices) {
            std::cout << "  " << dev << std::endl;
        }
        std::cout << std::endl;
    }
    
    return RUN_ALL_TESTS();
}
