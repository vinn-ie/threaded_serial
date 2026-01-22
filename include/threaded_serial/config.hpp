#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <cstdlib>

namespace threaded_serial {

/**
 * @brief Environment variable name for default serial port
 */
constexpr const char* ENV_SERIAL_PORT = "SERIAL_PORT";

/**
 * @brief Serial port parity options
 */
enum class Parity {
    None,
    Odd,
    Even
};

/**
 * @brief Serial port stop bits
 * 
 * Values match wjwwood/serial library for direct casting
 */
enum class StopBits {
    One = 1,            // stopbits_one
    Two = 2,            // stopbits_two
    OnePointFive = 3    // stopbits_one_point_five
};

/**
 * @brief Serial port flow control
 */
enum class FlowControl {
    None,
    Software,  // XON/XOFF
    Hardware   // RTS/CTS
};

/**
 * @brief Callback type for overflow notifications
 * @param bytes_dropped Number of bytes that were dropped
 */
using OverflowCallback = std::function<void(size_t bytes_dropped)>;

/**
 * @brief Callback type for received data
 * @param data Pointer to received data
 * @param length Number of bytes received
 */
using DataReceivedCallback = std::function<void(const uint8_t* data, size_t length)>;

/**
 * @brief Callback type for connection state changes
 * @param connected True if connected, false if disconnected
 * @param error_message Error message if disconnected due to error, empty otherwise
 */
using ConnectionStateCallback = std::function<void(bool connected, const std::string& error_message)>;

/**
 * @brief Configuration for ThreadedSerial
 */
struct ThreadedSerialConfig {
    /// Serial port path (e.g., "/dev/ttyUSB0" on Linux, "/dev/cu.usbserial-*" on macOS)
    /// If empty, falls back to SERIAL_PORT environment variable
    std::string port;
    
    /// Baud rate (default: 115200)
    uint32_t baud_rate = 115200;
    
    /// Data bits (default: 8)
    uint8_t data_bits = 8;
    
    /// Parity (default: None)
    Parity parity = Parity::None;
    
    /// Stop bits (default: One)
    StopBits stop_bits = StopBits::One;
    
    /// Flow control (default: None)
    FlowControl flow_control = FlowControl::None;
    
    /// Receive buffer size in bytes (default: 4096)
    size_t rx_buffer_size = 4096;
    
    /// Transmit buffer size in bytes (default: 4096)
    size_t tx_buffer_size = 4096;
    
    /// Read polling interval in microseconds (default: 100us for low latency)
    uint32_t read_poll_interval_us = 100;
    
    /// Write thread sleep interval in microseconds when idle (default: 100us)
    uint32_t write_poll_interval_us = 100;
    
    /// Callback invoked when RX buffer overflows
    OverflowCallback rx_overflow_callback;
    
    /// Callback invoked when TX buffer overflows
    OverflowCallback tx_overflow_callback;
    
    /// Callback invoked when data is received (called from read thread)
    DataReceivedCallback data_received_callback;
    
    /// Callback invoked when connection state changes
    ConnectionStateCallback connection_state_callback;
    
    /// Inter-byte timeout in milliseconds (0 = no timeout)
    uint32_t inter_byte_timeout_ms = 0;
    
    /// Read timeout in milliseconds (0 = no timeout)
    uint32_t read_timeout_ms = 10;
    
    /// Write timeout in milliseconds (0 = no timeout)
    uint32_t write_timeout_ms = 10;
    
    /// Block write() calls when TX buffer is full instead of dropping data
    /// When enabled, write() will wait for space to become available
    bool block_on_tx_full = false;
    
    /// Timeout for blocking writes in milliseconds (0 = wait forever)
    /// Only used when block_on_tx_full is true
    uint32_t tx_block_timeout_ms = 0;

    /**
     * @brief Get the effective port path, falling back to environment variable if not set
     * 
     * @return The port path to use
     */
    std::string get_effective_port() const {
        if (!port.empty()) {
            return port;
        }
        
        const char* env_port = std::getenv(ENV_SERIAL_PORT);
        if (env_port != nullptr) {
            return std::string(env_port);
        }
        
        return "";
    }

    /**
     * @brief Create a minimal config with just port and baud rate
     */
    static ThreadedSerialConfig simple(const std::string& port_path, uint32_t baud = 115200) {
        ThreadedSerialConfig config;
        config.port = port_path;
        config.baud_rate = baud;
        return config;
    }

    /**
     * @brief Create config using environment variable for port
     */
    static ThreadedSerialConfig from_env(uint32_t baud = 115200) {
        ThreadedSerialConfig config;
        config.baud_rate = baud;
        // port left empty, will use SERIAL_PORT env var
        return config;
    }
};

/**
 * @brief Performance metrics for callback invocations
 */
struct CallbackMetrics {
    /// Number of times the data received callback was invoked
    uint64_t invocation_count = 0;
    
    /// Total time spent in callbacks (nanoseconds)
    uint64_t total_duration_ns = 0;
    
    /// Maximum callback duration (nanoseconds)
    uint64_t max_duration_ns = 0;
    
    /// Minimum callback duration (nanoseconds, 0 if never invoked)
    uint64_t min_duration_ns = 0;
    
    /// Get average callback duration in nanoseconds
    double average_duration_ns() const {
        return invocation_count > 0 
            ? static_cast<double>(total_duration_ns) / invocation_count 
            : 0.0;
    }
    
    /// Get average callback duration in microseconds
    double average_duration_us() const {
        return average_duration_ns() / 1000.0;
    }
};

/**
 * @brief Status information for ThreadedSerial
 */
struct ThreadedSerialStatus {
    /// Whether the read thread is running
    bool read_thread_running = false;
    
    /// Whether the write thread is running
    bool write_thread_running = false;
    
    /// Whether the serial port is currently connected/open
    bool is_connected = false;
    
    /// Total bytes received since start
    uint64_t bytes_received = 0;
    
    /// Total bytes transmitted since start
    uint64_t bytes_transmitted = 0;
    
    /// Total bytes dropped on RX due to buffer overflow
    uint64_t bytes_dropped_rx = 0;
    
    /// Total bytes dropped on TX due to buffer overflow
    uint64_t bytes_dropped_tx = 0;
    
    /// Number of bytes currently in RX buffer
    size_t rx_buffer_used = 0;
    
    /// Number of bytes currently in TX buffer
    size_t tx_buffer_used = 0;
    
    /// Last error message (empty if no error)
    std::string last_error;
    
    /// Performance metrics for data received callback
    CallbackMetrics callback_metrics;
};

} // namespace threaded_serial
