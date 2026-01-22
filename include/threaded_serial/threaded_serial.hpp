#pragma once

#include "config.hpp"
#include "ring_buffer.hpp"

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

// Forward declaration to avoid including serial.h in header
namespace serial {
class Serial;
}

namespace threaded_serial {

/**
 * @brief Threaded serial port communication library
 * 
 * Provides dedicated read and write threads for low-latency serial communication.
 * Data is buffered in ring buffers with configurable sizes and overflow callbacks.
 * 
 * @example
 * ```cpp
 * ThreadedSerialConfig config{
 *     .port = "/dev/ttyUSB0",
 *     .baud_rate = 115200,
 *     .rx_buffer_size = 4096,
 *     .data_received_callback = [](const uint8_t* data, size_t len) {
 *         // Process received data
 *     }
 * };
 * 
 * ThreadedSerial serial(config);
 * serial.start();
 * 
 * // Write data
 * serial.write({0x01, 0x02, 0x03});
 * 
 * // Check status
 * auto status = serial.get_status();
 * ```
 */
class ThreadedSerial {
public:
    /**
     * @brief Construct ThreadedSerial with configuration
     * 
     * @param config Configuration settings
     */
    explicit ThreadedSerial(ThreadedSerialConfig config);

    /**
     * @brief Destructor - stops threads and closes port
     */
    ~ThreadedSerial();

    // Non-copyable
    ThreadedSerial(const ThreadedSerial&) = delete;
    ThreadedSerial& operator=(const ThreadedSerial&) = delete;

    /**
     * @brief Move constructor
     * 
     * @warning Moving a running ThreadedSerial instance is NOT supported.
     * The source instance MUST be stopped before moving. Moving a running
     * instance results in undefined behavior as threads may reference
     * moved-from data. Always call stop() before moving if unsure of state.
     * 
     * @param other Source instance (must not be running)
     */
    ThreadedSerial(ThreadedSerial&&) noexcept;

    /**
     * @brief Move assignment operator
     * 
     * @warning Moving a running ThreadedSerial instance is NOT supported.
     * The source instance MUST be stopped before moving. This operator
     * will stop() the destination instance before the move, but does NOT
     * stop the source instance. Moving a running source results in
     * undefined behavior.
     * 
     * @param other Source instance (must not be running)
     * @return Reference to this instance
     */
    ThreadedSerial& operator=(ThreadedSerial&&) noexcept;

    /**
     * @brief Start the serial port and communication threads
     * 
     * Opens the serial port and starts the read and write threads.
     * 
     * @return true if started successfully, false otherwise
     */
    bool start();

    /**
     * @brief Stop the communication threads and close the serial port
     * 
     * Waits for threads to finish processing and closes the port gracefully.
     */
    void stop();

    /**
     * @brief Check if the serial port is currently running
     * 
     * @return true if threads are running and port is open
     */
    bool is_running() const;

    /**
     * @brief Write data to the serial port
     * 
     * Data is queued in the TX buffer and written by the write thread.
     * 
     * Behavior depends on config.block_on_tx_full:
     * - false (default): Returns immediately, dropping excess data if buffer is full
     * - true: Blocks until all data is written or timeout expires
     * 
     * @param data Pointer to data to write
     * @param size Number of bytes to write
     * @return Number of bytes queued (may be less than size if buffer full or timeout)
     */
    size_t write(const uint8_t* data, size_t size);

    /**
     * @brief Write a string to the serial port
     * 
     * @param str String to write
     * @return Number of bytes queued
     */
    size_t write(const std::string& str);

    /**
     * @brief Write a single byte to the serial port
     * 
     * Behavior depends on config.block_on_tx_full:
     * - false (default): Returns immediately
     * - true: Blocks until written or timeout expires
     * 
     * @param byte Byte to write
     * @return true if queued successfully, false if buffer full or timeout
     */
    bool write(uint8_t byte);

    /**
     * @brief Read available data from the RX buffer
     * 
     * @param max_bytes Maximum number of bytes to read
     * @return Vector containing the read data
     */
    std::vector<uint8_t> read(size_t max_bytes);

    /**
     * @brief Read all available data from the RX buffer
     * 
     * @return Vector containing all available read data
     */
    std::vector<uint8_t> read();

    /**
     * @brief Read a single byte from the RX buffer
     * 
     * @return The byte if available, std::nullopt otherwise
     */
    std::optional<uint8_t> read_byte();

    /**
     * @brief Get the number of bytes available in the RX buffer
     * 
     * @return Number of bytes available to read
     */
    size_t available() const;

    /**
     * @brief Get the current status of the serial port
     * 
     * @return Status structure with thread states and statistics
     */
    ThreadedSerialStatus get_status() const;

    /**
     * @brief Set the callback for received data
     * 
     * The callback is invoked from the read thread when data is received.
     * Keep the callback fast to avoid blocking the read thread.
     * 
     * @param callback Callback function
     */
    void set_data_received_callback(DataReceivedCallback callback);

    /**
     * @brief Set the callback for connection state changes
     * 
     * @param callback Callback function
     */
    void set_connection_state_callback(ConnectionStateCallback callback);

    /**
     * @brief Set the RX overflow callback
     * 
     * @param callback Callback function
     */
    void set_rx_overflow_callback(OverflowCallback callback);

    /**
     * @brief Set the TX overflow callback
     * 
     * @param callback Callback function
     */
    void set_tx_overflow_callback(OverflowCallback callback);

    /**
     * @brief Clear the RX buffer
     */
    void clear_rx_buffer();

    /**
     * @brief Clear the TX buffer
     */
    void clear_tx_buffer();

    /**
     * @brief Flush the TX buffer (block until all data is written)
     * 
     * @param timeout_ms Maximum time to wait in milliseconds (0 = wait forever)
     * @return true if flushed successfully, false if timeout
     */
    bool flush(uint32_t timeout_ms = 0);

    /**
     * @brief Get the configured port path
     * 
     * @return The port path being used
     */
    std::string get_port() const;

    /**
     * @brief Get the configured baud rate
     * 
     * @return The baud rate
     */
    uint32_t get_baud_rate() const;

    /**
     * @brief Reset callback performance metrics
     * 
     * Useful for measuring callback latency over specific time periods.
     */
    void reset_callback_metrics();

    /**
     * @brief Get the last error message
     * 
     * @return The last error message, or empty string if no error
     */
    std::string get_last_error() const;

private:
    void read_thread_func();
    void write_thread_func();
    void notify_connection_state(bool connected, const std::string& error = "");

    ThreadedSerialConfig config_;
    std::unique_ptr<serial::Serial> serial_;
    
    RingBuffer<uint8_t> rx_buffer_;
    RingBuffer<uint8_t> tx_buffer_;

    std::thread read_thread_;
    std::thread write_thread_;

    std::atomic<bool> running_{false};
    std::atomic<bool> read_thread_running_{false};
    std::atomic<bool> write_thread_running_{false};
    std::atomic<bool> connected_{false};

    // Statistics
    std::atomic<uint64_t> bytes_received_{0};
    std::atomic<uint64_t> bytes_transmitted_{0};

    // Callback performance metrics
    mutable std::mutex metrics_mutex_;
    CallbackMetrics callback_metrics_;

    // Callbacks (protected by mutex for thread-safe updates)
    mutable std::mutex callback_mutex_;
    DataReceivedCallback data_received_callback_;
    ConnectionStateCallback connection_state_callback_;

    // Last error
    mutable std::mutex error_mutex_;
    std::string last_error_;
    
    // TX buffer space available signaling (for blocking writes)
    mutable std::mutex tx_space_mutex_;
    std::condition_variable tx_space_cv_;
};

} // namespace threaded_serial
