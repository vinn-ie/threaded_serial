/**
 * @file simple_example.cpp
 * @brief Simple example demonstrating basic ThreadedSerial usage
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
    // Set up signal handler for graceful shutdown
    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);

    // Get port from command line or environment
    std::string port;
    if (argc > 1) {
        port = argv[1];
    }

    // Create configuration
    threaded_serial::ThreadedSerialConfig config;
    config.port = port;  // If empty, will use SERIAL_PORT env var
    config.baud_rate = 115200;
    config.rx_buffer_size = 4096;
    config.tx_buffer_size = 4096;

    // Set up callbacks
    config.data_received_callback = [](const uint8_t* data, size_t length) {
        std::cout << "Received " << length << " bytes: ";
        for (size_t i = 0; i < length && i < 32; ++i) {
            std::cout << std::hex << static_cast<int>(data[i]) << " ";
        }
        if (length > 32) {
            std::cout << "...";
        }
        std::cout << std::dec << std::endl;
    };

    config.rx_overflow_callback = [](size_t dropped) {
        std::cerr << "RX overflow: " << dropped << " bytes dropped" << std::endl;
    };

    config.tx_overflow_callback = [](size_t dropped) {
        std::cerr << "TX overflow: " << dropped << " bytes dropped" << std::endl;
    };

    config.connection_state_callback = [](bool connected, const std::string& error) {
        if (connected) {
            std::cout << "Serial port connected" << std::endl;
        } else {
            std::cout << "Serial port disconnected";
            if (!error.empty()) {
                std::cout << ": " << error;
            }
            std::cout << std::endl;
        }
    };

    // Create and start serial port
    threaded_serial::ThreadedSerial serial(config);

    std::cout << "Starting serial port on " << serial.get_port() << " at " 
              << serial.get_baud_rate() << " baud..." << std::endl;

    if (!serial.start()) {
        auto status = serial.get_status();
        std::cerr << "Failed to start serial port: " << status.last_error << std::endl;
        return 1;
    }

    std::cout << "Serial port started. Press Ctrl+C to exit." << std::endl;
    std::cout << "Sending 'Hello' every second..." << std::endl;

    // Main loop
    while (g_running) {
        // Send a test message
        serial.write("Hello\n");

        // Print status
        auto status = serial.get_status();
        std::cout << "Status: RX=" << status.bytes_received 
                  << " TX=" << status.bytes_transmitted
                  << " RX_buf=" << status.rx_buffer_used
                  << " TX_buf=" << status.tx_buffer_used
                  << std::endl;

        std::this_thread::sleep_for(std::chrono::seconds(1));
    }

    std::cout << "Shutting down..." << std::endl;
    serial.stop();

    return 0;
}
