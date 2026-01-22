/**
 * @file ftdi_example.cpp
 * @brief Interactive two-device test using two FTDI-TTL USB converters
 *
 * This example demonstrates testing serial communication with real hardware.
 * Connect two FTDI-TTL USB adapters in a crossover configuration:
 *   TX(A) -> RX(B)
 *   TX(B) -> RX(A)
 *   GND   -> GND
 *
 * Usage:
 *   ./ftdi_example                           # Auto-detect ports
 *   ./ftdi_example /dev/ttyUSB0 /dev/ttyUSB1
 *   ./ftdi_example /dev/ttyUSB0 /dev/ttyUSB1 115200
 */

#include <threaded_serial/threaded_serial.hpp>

#include <algorithm>
#include <chrono>
#include <csignal>
#include <filesystem>
#include <iostream>
#include <numeric>
#include <thread>
#include <vector>

std::atomic<bool> g_running{true};

void signal_handler(int) {
    g_running = false;
}

/**
 * @brief Find available FTDI/USB serial devices
 */
std::vector<std::string> find_serial_devices() {
    std::vector<std::string> devices;
    
    try {
        for (const auto& entry : std::filesystem::directory_iterator("/dev")) {
            std::string name = entry.path().filename().string();
            // macOS FTDI
            if (name.find("tty.usbserial") != std::string::npos ||
                name.find("cu.usbserial") != std::string::npos) {
                devices.push_back(entry.path().string());
            }
            // Linux
            if (name.find("ttyUSB") != std::string::npos ||
                name.find("ttyACM") != std::string::npos) {
                devices.push_back(entry.path().string());
            }
        }
    } catch (...) {}
    
    std::sort(devices.begin(), devices.end());
    return devices;
}

void print_usage(const char* program) {
    std::cout << "Usage: " << program << " [port_a] [port_b] [baud_rate]" << std::endl;
    std::cout << std::endl;
    std::cout << "Wire two FTDI-TTL adapters in crossover:" << std::endl;
    std::cout << "  TX(A) -> RX(B)" << std::endl;
    std::cout << "  TX(B) -> RX(A)" << std::endl;
    std::cout << "  GND   -> GND" << std::endl;
    std::cout << std::endl;
    std::cout << "Examples:" << std::endl;
    std::cout << "  " << program << "                                # Auto-detect" << std::endl;
    std::cout << "  " << program << " /dev/ttyUSB0 /dev/ttyUSB1      # Specify ports" << std::endl;
    std::cout << "  " << program << " /dev/ttyUSB0 /dev/ttyUSB1 9600 # Custom baud" << std::endl;
}

struct TestStats {
    size_t bytes_sent{0};
    size_t bytes_received{0};
    size_t errors{0};
    std::vector<int64_t> latencies_us;
};

void run_basic_test(threaded_serial::ThreadedSerial& sender, 
                    threaded_serial::ThreadedSerial& receiver,
                    TestStats& stats) {
    std::cout << "\nRunning basic transmit test..." << std::endl;
    
    std::mutex rx_mutex;
    std::condition_variable rx_cv;
    std::vector<uint8_t> received;
    
    receiver.set_data_received_callback([&](const uint8_t* data, size_t len) {
        std::lock_guard<std::mutex> lock(rx_mutex);
        received.insert(received.end(), data, data + len);
        rx_cv.notify_all();
    });
    
    // Test data with known pattern
    std::vector<uint8_t> test_data = {0x00, 0x55, 0xAA, 0xFF, 0x12, 0x34, 0x56, 0x78};
    
    sender.write(test_data.data(), test_data.size());
    sender.flush(1000);
    stats.bytes_sent += test_data.size();
    
    // Wait for data
    {
        std::unique_lock<std::mutex> lock(rx_mutex);
        rx_cv.wait_for(lock, std::chrono::seconds(2), [&] {
            return received.size() >= test_data.size();
        });
    }
    
    stats.bytes_received += received.size();
    
    if (received == test_data) {
        std::cout << "   Basic test PASSED (" << received.size() << " bytes)" << std::endl;
    } else {
        std::cout << "   Basic test FAILED" << std::endl;
        std::cout << "      Sent: " << test_data.size() << " bytes" << std::endl;
        std::cout << "      Received: " << received.size() << " bytes" << std::endl;
        stats.errors++;
    }
}

void run_bidirectional_test(threaded_serial::ThreadedSerial& port_a,
                            threaded_serial::ThreadedSerial& port_b,
                            TestStats& stats) {
    std::cout << "\nRunning bidirectional test..." << std::endl;
    
    std::mutex mutex_a, mutex_b;
    std::condition_variable cv_a, cv_b;
    std::vector<uint8_t> recv_at_a, recv_at_b;
    
    port_a.set_data_received_callback([&](const uint8_t* data, size_t len) {
        std::lock_guard<std::mutex> lock(mutex_a);
        recv_at_a.insert(recv_at_a.end(), data, data + len);
        cv_a.notify_all();
    });
    
    port_b.set_data_received_callback([&](const uint8_t* data, size_t len) {
        std::lock_guard<std::mutex> lock(mutex_b);
        recv_at_b.insert(recv_at_b.end(), data, data + len);
        cv_b.notify_all();
    });
    
    std::string msg_a = "Hello from A!";
    std::string msg_b = "Hello from B!";
    
    port_a.write(msg_a);
    port_b.write(msg_b);
    stats.bytes_sent += msg_a.size() + msg_b.size();
    
    port_a.flush(1000);
    port_b.flush(1000);
    
    // Wait for both
    {
        std::unique_lock<std::mutex> lock(mutex_a);
        cv_a.wait_for(lock, std::chrono::seconds(2), [&] { return recv_at_a.size() >= msg_b.size(); });
    }
    {
        std::unique_lock<std::mutex> lock(mutex_b);
        cv_b.wait_for(lock, std::chrono::seconds(2), [&] { return recv_at_b.size() >= msg_a.size(); });
    }
    
    stats.bytes_received += recv_at_a.size() + recv_at_b.size();
    
    std::string got_at_a(recv_at_a.begin(), recv_at_a.end());
    std::string got_at_b(recv_at_b.begin(), recv_at_b.end());
    
    if (got_at_a == msg_b && got_at_b == msg_a) {
        std::cout << "   Bidirectional test PASSED" << std::endl;
    } else {
        std::cout << "   Bidirectional test FAILED" << std::endl;
        stats.errors++;
    }
}

void run_throughput_test(threaded_serial::ThreadedSerial& sender,
                         threaded_serial::ThreadedSerial& receiver,
                         TestStats& stats) {
    std::cout << "\nRunning throughput test (8KB)..." << std::endl;
    
    constexpr size_t DATA_SIZE = 8192;
    std::atomic<size_t> received{0};
    std::vector<uint8_t> rx_buffer;
    std::mutex rx_mutex;
    
    receiver.set_data_received_callback([&](const uint8_t* data, size_t len) {
        std::lock_guard<std::mutex> lock(rx_mutex);
        rx_buffer.insert(rx_buffer.end(), data, data + len);
        received += len;
    });
    
    // Generate test data
    std::vector<uint8_t> test_data(DATA_SIZE);
    for (size_t i = 0; i < DATA_SIZE; i++) {
        test_data[i] = static_cast<uint8_t>(i & 0xFF);
    }
    
    auto start = std::chrono::steady_clock::now();
    sender.write(test_data.data(), test_data.size());
    sender.flush(10000);
    stats.bytes_sent += DATA_SIZE;
    
    // Wait for all data
    while (received < DATA_SIZE) {
        if (std::chrono::steady_clock::now() - start > std::chrono::seconds(15)) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start).count();
    
    stats.bytes_received += received.load();
    
    double throughput = (received.load() * 1000.0) / elapsed;
    
    std::cout << "   Received: " << received << "/" << DATA_SIZE << " bytes" << std::endl;
    std::cout << "   Time: " << elapsed << " ms" << std::endl;
    std::cout << "   Throughput: " << std::fixed << std::setprecision(1) << throughput << " bytes/sec" << std::endl;
    
    // Verify integrity
    bool integrity_ok = true;
    {
        std::lock_guard<std::mutex> lock(rx_mutex);
        if (rx_buffer.size() == DATA_SIZE) {
            for (size_t i = 0; i < DATA_SIZE; i++) {
                if (rx_buffer[i] != static_cast<uint8_t>(i & 0xFF)) {
                    integrity_ok = false;
                    break;
                }
            }
        } else {
            integrity_ok = false;
        }
    }
    
    if (received >= DATA_SIZE && integrity_ok) {
        std::cout << "   Throughput test PASSED" << std::endl;
    } else {
        std::cout << "   Throughput test FAILED" << std::endl;
        stats.errors++;
    }
}

void run_latency_test(threaded_serial::ThreadedSerial& port_a,
                      threaded_serial::ThreadedSerial& port_b,
                      TestStats& stats) {
    std::cout << "\nRunning latency test (echo round-trip)..." << std::endl;
    
    std::mutex echo_mutex;
    std::condition_variable echo_cv;
    bool echo_received = false;
    
    // B echoes everything back
    port_b.set_data_received_callback([&port_b](const uint8_t* data, size_t len) {
        port_b.write(data, len);
    });
    
    // A waits for echo
    port_a.set_data_received_callback([&](const uint8_t*, size_t) {
        std::lock_guard<std::mutex> lock(echo_mutex);
        echo_received = true;
        echo_cv.notify_all();
    });
    
    constexpr int NUM_SAMPLES = 30;
    
    for (int i = 0; i < NUM_SAMPLES && g_running; i++) {
        echo_received = false;
        
        auto start = std::chrono::high_resolution_clock::now();
        port_a.write(static_cast<uint8_t>(i));
        stats.bytes_sent++;
        
        {
            std::unique_lock<std::mutex> lock(echo_mutex);
            echo_cv.wait_for(lock, std::chrono::milliseconds(200), [&] { return echo_received; });
        }
        
        auto end = std::chrono::high_resolution_clock::now();
        
        if (echo_received) {
            stats.bytes_received++;
            stats.latencies_us.push_back(
                std::chrono::duration_cast<std::chrono::microseconds>(end - start).count());
        }
        
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    
    if (!stats.latencies_us.empty()) {
        std::sort(stats.latencies_us.begin(), stats.latencies_us.end());
        int64_t min = stats.latencies_us.front();
        int64_t max = stats.latencies_us.back();
        int64_t median = stats.latencies_us[stats.latencies_us.size() / 2];
        int64_t sum = std::accumulate(stats.latencies_us.begin(), stats.latencies_us.end(), int64_t(0));
        int64_t avg = sum / stats.latencies_us.size();
        
        std::cout << "   Samples: " << stats.latencies_us.size() << "/" << NUM_SAMPLES << std::endl;
        std::cout << "   Min:     " << min << " µs" << std::endl;
        std::cout << "   Max:     " << max << " µs" << std::endl;
        std::cout << "   Median:  " << median << " µs" << std::endl;
        std::cout << "   Average: " << avg << " µs" << std::endl;
        
        if (stats.latencies_us.size() >= NUM_SAMPLES / 2) {
            std::cout << "   Latency test PASSED" << std::endl;
        } else {
            std::cout << "   Latency test FAILED (too many dropped)" << std::endl;
            stats.errors++;
        }
    } else {
        std::cout << "   Latency test FAILED (no responses)" << std::endl;
        stats.errors++;
    }
}

int main(int argc, char* argv[]) {
    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);
    
    std::cout << "╔═══════════════════════════════════════════════╗" << std::endl;
    std::cout << "║   FTDI-TTL Loopback Test                      ║" << std::endl;
    std::cout << "╚═══════════════════════════════════════════════╝" << std::endl;
    
    std::string port_a, port_b;
    uint32_t baud_rate = 115200;
    
    // Parse arguments
    if (argc >= 3) {
        port_a = argv[1];
        port_b = argv[2];
        if (argc >= 4) {
            baud_rate = std::stoul(argv[3]);
        }
    } else if (argc == 2 && (std::string(argv[1]) == "-h" || std::string(argv[1]) == "--help")) {
        print_usage(argv[0]);
        return 0;
    } else {
        // Auto-detect
        auto devices = find_serial_devices();
        if (devices.size() >= 2) {
            port_a = devices[0];
            port_b = devices[1];
            std::cout << "\nAuto-detected ports:" << std::endl;
            std::cout << "   Port A: " << port_a << std::endl;
            std::cout << "   Port B: " << port_b << std::endl;
        } else {
            std::cout << "\nCould not auto-detect two serial ports." << std::endl;
            std::cout << "   Found " << devices.size() << " device(s):" << std::endl;
            for (const auto& d : devices) {
                std::cout << "     " << d << std::endl;
            }
            std::cout << std::endl;
            print_usage(argv[0]);
            return 1;
        }
    }
    
    std::cout << "\nConfiguration:" << std::endl;
    std::cout << "   Port A:    " << port_a << std::endl;
    std::cout << "   Port B:    " << port_b << std::endl;
    std::cout << "   Baud rate: " << baud_rate << std::endl;
    
    // Create serial ports
    threaded_serial::ThreadedSerialConfig config_a, config_b;
    config_a.port = port_a;
    config_b.port = port_b;
    config_a.baud_rate = config_b.baud_rate = baud_rate;
    config_a.rx_buffer_size = config_b.rx_buffer_size = 16384;
    config_a.tx_buffer_size = config_b.tx_buffer_size = 16384;
    config_a.block_on_tx_full = config_b.block_on_tx_full = true;
    config_a.tx_block_timeout_ms = config_b.tx_block_timeout_ms = 5000;
    
    threaded_serial::ThreadedSerial serial_a(config_a);
    threaded_serial::ThreadedSerial serial_b(config_b);
    
    // Start both ports
    std::cout << "\nOpening serial ports..." << std::endl;
    
    if (!serial_a.start()) {
        std::cout << "Failed to open " << port_a << ": " << serial_a.get_last_error() << std::endl;
        return 1;
    }
    std::cout << "   Port A opened" << std::endl;
    
    if (!serial_b.start()) {
        std::cout << "Failed to open " << port_b << ": " << serial_b.get_last_error() << std::endl;
        serial_a.stop();
        return 1;
    }
    std::cout << "   Port B opened" << std::endl;
    
    // Allow ports to settle
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    
    // Run tests
    TestStats stats;
    
    run_basic_test(serial_a, serial_b, stats);
    if (!g_running) goto cleanup;
    
    run_bidirectional_test(serial_a, serial_b, stats);
    if (!g_running) goto cleanup;
    
    run_throughput_test(serial_a, serial_b, stats);
    if (!g_running) goto cleanup;
    
    run_latency_test(serial_a, serial_b, stats);
    
cleanup:
    // Print summary
    std::cout << "\n╔═══════════════════════════════════════════════╗" << std::endl;
    std::cout << "║   Test Summary                                ║" << std::endl;
    std::cout << "╚═══════════════════════════════════════════════╝" << std::endl;
    std::cout << "   Bytes sent:     " << stats.bytes_sent << std::endl;
    std::cout << "   Bytes received: " << stats.bytes_received << std::endl;
    std::cout << "   Errors:         " << stats.errors << std::endl;
    
    if (stats.errors == 0) {
        std::cout << "\n   All tests PASSED!" << std::endl;
    } else {
        std::cout << "\n   " << stats.errors << " test(s) FAILED" << std::endl;
    }
    
    // Cleanup
    serial_a.stop();
    serial_b.stop();
    
    std::cout << "\nDone!" << std::endl;
    
    return stats.errors > 0 ? 1 : 0;
}
