#include "threaded_serial/threaded_serial.hpp"

#include <serial/serial.h>
#include <chrono>
#include <algorithm>

// Platform-specific thread naming
#if defined(__linux__)
    #include <pthread.h>
    #define SET_THREAD_NAME(name) pthread_setname_np(pthread_self(), name)
#elif defined(__APPLE__)
    #include <pthread.h>
    #define SET_THREAD_NAME(name) pthread_setname_np(name)
#else
    #define SET_THREAD_NAME(name) ((void)0)
#endif

namespace threaded_serial {

ThreadedSerial::ThreadedSerial(ThreadedSerialConfig config)
    : config_(std::move(config))
    , rx_buffer_(config_.rx_buffer_size, config_.rx_overflow_callback)
    , tx_buffer_(config_.tx_buffer_size, config_.tx_overflow_callback)
    , data_received_callback_(config_.data_received_callback)
    , connection_state_callback_(config_.connection_state_callback)
{
}

ThreadedSerial::~ThreadedSerial() {
    stop();
}

ThreadedSerial::ThreadedSerial(ThreadedSerial&& other) noexcept
    : config_(std::move(other.config_))
    , serial_(std::move(other.serial_))
    , rx_buffer_(std::move(other.rx_buffer_))
    , tx_buffer_(std::move(other.tx_buffer_))
    , running_(other.running_.load())
    , read_thread_running_(other.read_thread_running_.load())
    , write_thread_running_(other.write_thread_running_.load())
    , connected_(other.connected_.load())
    , bytes_received_(other.bytes_received_.load())
    , bytes_transmitted_(other.bytes_transmitted_.load())
{
    other.running_ = false;
    other.read_thread_running_ = false;
    other.write_thread_running_ = false;
    other.connected_ = false;
}

ThreadedSerial& ThreadedSerial::operator=(ThreadedSerial&& other) noexcept {
    if (this != &other) {
        stop();
        
        config_ = std::move(other.config_);
        serial_ = std::move(other.serial_);
        rx_buffer_ = std::move(other.rx_buffer_);
        tx_buffer_ = std::move(other.tx_buffer_);
        running_ = other.running_.load();
        read_thread_running_ = other.read_thread_running_.load();
        write_thread_running_ = other.write_thread_running_.load();
        connected_ = other.connected_.load();
        bytes_received_ = other.bytes_received_.load();
        bytes_transmitted_ = other.bytes_transmitted_.load();
        
        other.running_ = false;
        other.read_thread_running_ = false;
        other.write_thread_running_ = false;
        other.connected_ = false;
    }
    return *this;
}

bool ThreadedSerial::start() {
    if (running_) {
        return true;  // Already running
    }

    std::string port_path = config_.get_effective_port();
    if (port_path.empty()) {
        std::lock_guard<std::mutex> lock(error_mutex_);
        last_error_ = "No port specified and SERIAL_PORT environment variable not set";
        return false;
    }

    try {
        // Configure timeout
        serial::Timeout timeout = serial::Timeout::simpleTimeout(config_.read_timeout_ms);
        if (config_.inter_byte_timeout_ms > 0) {
            timeout.inter_byte_timeout = config_.inter_byte_timeout_ms;
        }
        timeout.write_timeout_constant = config_.write_timeout_ms;

        // Create and configure serial port
        serial_ = std::make_unique<serial::Serial>(
            port_path,
            config_.baud_rate,
            timeout,
            static_cast<serial::bytesize_t>(config_.data_bits),
            static_cast<serial::parity_t>(config_.parity),
            static_cast<serial::stopbits_t>(config_.stop_bits),
            static_cast<serial::flowcontrol_t>(config_.flow_control)
        );

        if (!serial_->isOpen()) {
            std::lock_guard<std::mutex> lock(error_mutex_);
            last_error_ = "Failed to open serial port: " + port_path;
            serial_.reset();
            return false;
        }

        running_ = true;
        connected_ = true;
        
        // Clear buffers
        rx_buffer_.clear();
        tx_buffer_.clear();
        
        // Reset statistics
        bytes_received_ = 0;
        bytes_transmitted_ = 0;

        // Start threads
        read_thread_ = std::thread(&ThreadedSerial::read_thread_func, this);
        write_thread_ = std::thread(&ThreadedSerial::write_thread_func, this);

        notify_connection_state(true);
        
        return true;

    } catch (const serial::IOException& e) {
        std::lock_guard<std::mutex> lock(error_mutex_);
        last_error_ = std::string("Serial IO exception: ") + e.what();
        serial_.reset();
        return false;
    } catch (const serial::PortNotOpenedException& e) {
        std::lock_guard<std::mutex> lock(error_mutex_);
        last_error_ = std::string("Port not opened: ") + e.what();
        serial_.reset();
        return false;
    } catch (const std::exception& e) {
        std::lock_guard<std::mutex> lock(error_mutex_);
        last_error_ = std::string("Exception: ") + e.what();
        serial_.reset();
        return false;
    }
}

void ThreadedSerial::stop() {
    if (!running_) {
        return;
    }

    running_ = false;

    // Wake up any threads waiting for TX buffer space
    tx_space_cv_.notify_all();

    // Wait for threads to finish
    if (read_thread_.joinable()) {
        read_thread_.join();
    }
    if (write_thread_.joinable()) {
        write_thread_.join();
    }

    // Close serial port
    if (serial_ && serial_->isOpen()) {
        try {
            serial_->close();
        } catch (...) {
            // Ignore errors during close
        }
    }

    connected_ = false;
    notify_connection_state(false);
}

bool ThreadedSerial::is_running() const {
    return running_ && connected_;
}

size_t ThreadedSerial::write(const uint8_t* data, size_t size) {
    if (!running_) {
        return 0;
    }

    if (!config_.block_on_tx_full) {
        // Non-blocking: write what fits, drop the rest
        return tx_buffer_.push(data, size);
    }

    // Blocking mode: wait for space and write all data
    size_t total_written = 0;
    auto timeout = std::chrono::milliseconds(config_.tx_block_timeout_ms);
    auto start = std::chrono::steady_clock::now();

    while (total_written < size && running_) {
        // Check available space first to avoid dropping data
        size_t available = tx_buffer_.available_space();
        
        if (available > 0) {
            // Only push what will fit to avoid triggering overflow callback
            size_t remaining = size - total_written;
            size_t to_write = std::min(available, remaining);
            size_t written = tx_buffer_.push(data + total_written, to_write);
            total_written += written;
        }

        if (total_written >= size) {
            break;
        }

        // Wait for space to become available
        std::unique_lock<std::mutex> lock(tx_space_mutex_);
        
        auto wait_predicate = [this]() {
            return tx_buffer_.available_space() > 0 || !running_;
        };

        if (config_.tx_block_timeout_ms > 0) {
            // Calculate remaining timeout
            auto elapsed = std::chrono::steady_clock::now() - start;
            auto remaining = timeout - std::chrono::duration_cast<std::chrono::milliseconds>(elapsed);
            
            if (remaining <= std::chrono::milliseconds::zero()) {
                break; // Timeout expired
            }
            
            tx_space_cv_.wait_for(lock, remaining, wait_predicate);
        } else {
            // Wait indefinitely
            tx_space_cv_.wait(lock, wait_predicate);
        }
    }

    return total_written;
}

size_t ThreadedSerial::write(const std::string& str) {
    return write(
        reinterpret_cast<const uint8_t*>(str.data()),
        str.size()
    );
}

bool ThreadedSerial::write(uint8_t byte) {
    if (!running_) {
        return false;
    }

    if (!config_.block_on_tx_full) {
        // Non-blocking: try once
        return tx_buffer_.push(byte);
    }

    // Blocking mode: wait for space
    auto timeout = std::chrono::milliseconds(config_.tx_block_timeout_ms);
    auto start = std::chrono::steady_clock::now();

    while (running_) {
        if (tx_buffer_.push(byte)) {
            return true;
        }

        // Wait for space to become available
        std::unique_lock<std::mutex> lock(tx_space_mutex_);
        
        auto wait_predicate = [this]() {
            return tx_buffer_.available_space() > 0 || !running_;
        };

        if (config_.tx_block_timeout_ms > 0) {
            auto elapsed = std::chrono::steady_clock::now() - start;
            auto remaining = timeout - std::chrono::duration_cast<std::chrono::milliseconds>(elapsed);
            
            if (remaining <= std::chrono::milliseconds::zero()) {
                return false; // Timeout expired
            }
            
            tx_space_cv_.wait_for(lock, remaining, wait_predicate);
        } else {
            tx_space_cv_.wait(lock, wait_predicate);
        }
    }

    return false;
}

std::vector<uint8_t> ThreadedSerial::read(size_t max_bytes) {
    if (max_bytes == 0) {
        return rx_buffer_.pop_all();
    }
    return rx_buffer_.pop(max_bytes);
}

std::vector<uint8_t> ThreadedSerial::read() {
    return read(0);
}

std::optional<uint8_t> ThreadedSerial::read_byte() {
    return rx_buffer_.pop_one();
}

size_t ThreadedSerial::available() const {
    return rx_buffer_.size();
}

ThreadedSerialStatus ThreadedSerial::get_status() const {
    ThreadedSerialStatus status;
    status.read_thread_running = read_thread_running_;
    status.write_thread_running = write_thread_running_;
    status.is_connected = connected_;
    status.bytes_received = bytes_received_;
    status.bytes_transmitted = bytes_transmitted_;
    status.bytes_dropped_rx = rx_buffer_.total_dropped();
    status.bytes_dropped_tx = tx_buffer_.total_dropped();
    status.rx_buffer_used = rx_buffer_.size();
    status.tx_buffer_used = tx_buffer_.size();
    
    {
        std::lock_guard<std::mutex> lock(error_mutex_);
        status.last_error = last_error_;
    }
    
    {
        std::lock_guard<std::mutex> lock(metrics_mutex_);
        status.callback_metrics = callback_metrics_;
    }
    
    return status;
}

void ThreadedSerial::set_data_received_callback(DataReceivedCallback callback) {
    std::lock_guard<std::mutex> lock(callback_mutex_);
    data_received_callback_ = std::move(callback);
}

void ThreadedSerial::set_connection_state_callback(ConnectionStateCallback callback) {
    std::lock_guard<std::mutex> lock(callback_mutex_);
    connection_state_callback_ = std::move(callback);
}

void ThreadedSerial::set_rx_overflow_callback(OverflowCallback callback) {
    rx_buffer_.set_overflow_callback(std::move(callback));
}

void ThreadedSerial::set_tx_overflow_callback(OverflowCallback callback) {
    tx_buffer_.set_overflow_callback(std::move(callback));
}

void ThreadedSerial::clear_rx_buffer() {
    rx_buffer_.clear();
}

void ThreadedSerial::clear_tx_buffer() {
    tx_buffer_.clear();
}

bool ThreadedSerial::flush(uint32_t timeout_ms) {
    auto start = std::chrono::steady_clock::now();
    
    while (!tx_buffer_.empty()) {
        if (timeout_ms > 0) {
            auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - start
            ).count();
            
            if (elapsed >= timeout_ms) {
                return false;
            }
        }
        
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
    
    return true;
}

std::string ThreadedSerial::get_port() const {
    return config_.get_effective_port();
}

uint32_t ThreadedSerial::get_baud_rate() const {
    return config_.baud_rate;
}

void ThreadedSerial::reset_callback_metrics() {
    std::lock_guard<std::mutex> lock(metrics_mutex_);
    callback_metrics_ = CallbackMetrics{};
}

void ThreadedSerial::read_thread_func() {
    SET_THREAD_NAME("serial_read");
    read_thread_running_ = true;
    
    std::vector<uint8_t> buffer(256);  // Temporary read buffer
    
    while (running_) {
        try {
            if (serial_ && serial_->isOpen()) {
                size_t bytes_available = serial_->available();
                
                if (bytes_available > 0) {
                    // Read up to buffer size
                    size_t to_read = std::min(bytes_available, buffer.size());
                    size_t bytes_read = serial_->read(buffer.data(), to_read);
                    
                    if (bytes_read > 0) {
                        bytes_received_ += bytes_read;
                        
                        // Check if callback is set
                        DataReceivedCallback callback;
                        {
                            std::lock_guard<std::mutex> lock(callback_mutex_);
                            callback = data_received_callback_;
                        }
                        
                        if (callback) {
                            // Callback mode: data goes directly to callback, bypass ring buffer
                            auto start = std::chrono::steady_clock::now();
                            callback(buffer.data(), bytes_read);
                            auto end = std::chrono::steady_clock::now();
                            
                            // Update metrics
                            auto duration_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                                end - start).count();
                            
                            std::lock_guard<std::mutex> lock(metrics_mutex_);
                            callback_metrics_.invocation_count++;
                            callback_metrics_.total_duration_ns += duration_ns;
                            
                            if (duration_ns > static_cast<int64_t>(callback_metrics_.max_duration_ns)) {
                                callback_metrics_.max_duration_ns = duration_ns;
                            }
                            if (callback_metrics_.min_duration_ns == 0 || 
                                duration_ns < static_cast<int64_t>(callback_metrics_.min_duration_ns)) {
                                callback_metrics_.min_duration_ns = duration_ns;
                            }
                        } else {
                            // Polling mode: data goes to ring buffer for read() calls
                            rx_buffer_.push(buffer.data(), bytes_read);
                        }
                    }
                } else {
                    // No data available, sleep briefly
                    std::this_thread::sleep_for(
                        std::chrono::microseconds(config_.read_poll_interval_us)
                    );
                }
            } else {
                // Port closed
                if (connected_) {
                    connected_ = false;
                    notify_connection_state(false, "Serial port closed unexpectedly");
                }
                break;
            }
        } catch (const serial::IOException& e) {
            std::lock_guard<std::mutex> lock(error_mutex_);
            last_error_ = std::string("Read error: ") + e.what();
            connected_ = false;
            notify_connection_state(false, last_error_);
            break;
        } catch (const std::exception& e) {
            std::lock_guard<std::mutex> lock(error_mutex_);
            last_error_ = std::string("Read exception: ") + e.what();
            // Continue trying
        }
    }
    
    read_thread_running_ = false;
}

void ThreadedSerial::write_thread_func() {
    SET_THREAD_NAME("serial_write");
    write_thread_running_ = true;
    
    while (running_) {
        try {
            // Get data from TX buffer
            auto data = tx_buffer_.pop_all();
            
            if (!data.empty()) {
                // Notify any threads waiting for TX buffer space
                tx_space_cv_.notify_all();
                
                if (serial_ && serial_->isOpen()) {
                    size_t bytes_written = serial_->write(data);
                    bytes_transmitted_ += bytes_written;
                }
            }
            
            // Idle sleep if no work pending
            if (tx_buffer_.empty()) {
                std::this_thread::sleep_for(
                    std::chrono::microseconds(config_.write_poll_interval_us)
                );
            }
            
        } catch (const serial::IOException& e) {
            std::lock_guard<std::mutex> lock(error_mutex_);
            last_error_ = std::string("Write error: ") + e.what();
            connected_ = false;
            notify_connection_state(false, last_error_);
            break;
        } catch (const std::exception& e) {
            std::lock_guard<std::mutex> lock(error_mutex_);
            last_error_ = std::string("Write exception: ") + e.what();
            // Continue trying
        }
    }
    
    // Wake up any threads still waiting for space (they will exit due to !running_)
    tx_space_cv_.notify_all();
    
    write_thread_running_ = false;
}

void ThreadedSerial::notify_connection_state(bool connected, const std::string& error) {
    ConnectionStateCallback callback;
    {
        std::lock_guard<std::mutex> lock(callback_mutex_);
        callback = connection_state_callback_;
    }
    
    if (callback) {
        callback(connected, error);
    }
}

std::string ThreadedSerial::get_last_error() const {
    std::lock_guard<std::mutex> lock(error_mutex_);
    return last_error_;
}

} // namespace threaded_serial
