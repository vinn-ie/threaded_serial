/**
 * @file echo_example.cpp
 * @brief Echo example - receives data and echoes it back
 */

#include <threaded_serial/threaded_serial.hpp>
#include <iostream>
#include <thread>
#include <chrono>
#include <csignal>

std::atomic<bool> g_running{true};

void signal_handler(int /*signal*/) {
    g_running = false;
}

int main(int argc, char* argv[]) {
    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);

    std::string port;
    uint32_t baud = 115200;

    if (argc > 1) {
        port = argv[1];
    }
    if (argc > 2) {
        baud = std::stoul(argv[2]);
    }

    // Use the simple config factory
    auto config = threaded_serial::ThreadedSerialConfig::simple(port, baud);

    // Create serial port
    threaded_serial::ThreadedSerial serial(config);

    // Set callback to echo received data
    serial.set_data_received_callback([&serial](const uint8_t* data, size_t length) {
        // Echo back immediately
        serial.write(data, length);
        
        // Also print to console
        std::string str(reinterpret_cast<const char*>(data), length);
        std::cout << "Echo: " << str << std::flush;
    });

    serial.set_connection_state_callback([](bool connected, const std::string& error) {
        if (connected) {
            std::cout << "Connected" << std::endl;
        } else {
            std::cout << "Disconnected: " << error << std::endl;
        }
    });

    std::cout << "Starting echo server on " << serial.get_port() 
              << " at " << serial.get_baud_rate() << " baud..." << std::endl;

    if (!serial.start()) {
        auto status = serial.get_status();
        std::cerr << "Failed to start: " << status.last_error << std::endl;
        return 1;
    }

    std::cout << "Echo server running. Press Ctrl+C to exit." << std::endl;

    while (g_running) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    serial.stop();
    std::cout << "Goodbye!" << std::endl;

    return 0;
}
