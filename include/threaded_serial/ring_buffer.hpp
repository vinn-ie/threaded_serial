#pragma once

#include <cstddef>
#include <cstring>
#include <functional>
#include <mutex>
#include <vector>
#include <optional>
#include <algorithm>

namespace threaded_serial {

/**
 * @brief Thread-safe ring buffer with overflow callback support
 * 
 * @tparam T Element type (typically uint8_t for serial data)
 */
template <typename T>
class RingBuffer {
public:
    using OverflowCallback = std::function<void(size_t bytes_dropped)>;

    /**
     * @brief Construct a ring buffer with specified capacity
     * 
     * @param capacity Maximum number of elements the buffer can hold
     * @param overflow_callback Optional callback invoked when data is dropped due to overflow
     */
    explicit RingBuffer(size_t capacity, OverflowCallback overflow_callback = nullptr)
        : buffer_(capacity)
        , capacity_(capacity)
        , overflow_callback_(std::move(overflow_callback))
    {}

    // Non-copyable due to mutex
    RingBuffer(const RingBuffer&) = delete;
    RingBuffer& operator=(const RingBuffer&) = delete;

    /**
     * @brief Move constructor - transfers buffer contents
     */
    RingBuffer(RingBuffer&& other) noexcept {
        std::lock_guard<std::mutex> lock(other.mutex_);
        buffer_ = std::move(other.buffer_);
        capacity_ = other.capacity_;
        read_pos_ = other.read_pos_;
        write_pos_ = other.write_pos_;
        size_ = other.size_;
        total_dropped_ = other.total_dropped_;
        overflow_callback_ = std::move(other.overflow_callback_);
        
        // Reset other
        other.capacity_ = 0;
        other.read_pos_ = 0;
        other.write_pos_ = 0;
        other.size_ = 0;
        other.total_dropped_ = 0;
    }

    /**
     * @brief Move assignment operator - transfers buffer contents
     */
    RingBuffer& operator=(RingBuffer&& other) noexcept {
        if (this != &other) {
            std::scoped_lock lock(mutex_, other.mutex_);
            buffer_ = std::move(other.buffer_);
            capacity_ = other.capacity_;
            read_pos_ = other.read_pos_;
            write_pos_ = other.write_pos_;
            size_ = other.size_;
            total_dropped_ = other.total_dropped_;
            overflow_callback_ = std::move(other.overflow_callback_);
            
            // Reset other
            other.capacity_ = 0;
            other.read_pos_ = 0;
            other.write_pos_ = 0;
            other.size_ = 0;
            other.total_dropped_ = 0;
        }
        return *this;
    }

    /**
     * @brief Push data into the buffer using optimized bulk copy
     * 
     * Uses memcpy for contiguous regions when T is trivially copyable,
     * providing better throughput for large data transfers.
     * 
     * @param data Pointer to data to push
     * @param count Number of elements to push
     * @return Number of bytes actually written (may be less than count if overflow)
     */
    size_t push(const T* data, size_t count) {
        size_t bytes_written = 0;
        size_t bytes_dropped = 0;
        OverflowCallback callback_copy;

        {
            std::lock_guard<std::mutex> lock(mutex_);
            
            size_t available_space = capacity_ - size_;
            size_t to_write = std::min(available_space, count);
            bytes_dropped = count - to_write;
            
            if (to_write > 0) {
                if constexpr (std::is_trivially_copyable_v<T>) {
                    // Optimized bulk copy using memcpy
                    size_t first_chunk = std::min(to_write, capacity_ - write_pos_);
                    std::memcpy(&buffer_[write_pos_], data, first_chunk * sizeof(T));
                    
                    if (to_write > first_chunk) {
                        // Wrap around to beginning
                        std::memcpy(&buffer_[0], data + first_chunk, 
                                   (to_write - first_chunk) * sizeof(T));
                    }
                    
                    write_pos_ = (write_pos_ + to_write) % capacity_;
                    size_ += to_write;
                } else {
                    // Fallback for non-trivially copyable types (element-wise assign)
                    // Expect slower throughput; prefer trivially copyable payloads for bulk paths.
                    for (size_t i = 0; i < to_write; ++i) {
                        buffer_[write_pos_] = data[i];
                        write_pos_ = (write_pos_ + 1) % capacity_;
                        ++size_;
                    }
                }
                bytes_written = to_write;
            }

            if (bytes_dropped > 0) {
                total_dropped_ += bytes_dropped;
                callback_copy = overflow_callback_;
            }
        }

        // Invoke callback outside lock to prevent user deadlocks
        if (bytes_dropped > 0 && callback_copy) {
            callback_copy(bytes_dropped);
        }

        return bytes_written;
    }

    /**
     * @brief Push a single element into the buffer
     * 
     * @param value Element to push
     * @return true if successful, false if buffer is full
     */
    bool push(const T& value) {
        bool success = false;
        bool dropped = false;
        OverflowCallback callback_copy;

        {
            std::lock_guard<std::mutex> lock(mutex_);
            
            if (size_ >= capacity_) {
                ++total_dropped_;
                dropped = true;
                callback_copy = overflow_callback_;
            } else {
                buffer_[write_pos_] = value;
                write_pos_ = (write_pos_ + 1) % capacity_;
                ++size_;
                success = true;
            }
        }

        // Invoke callback outside lock to prevent user deadlocks
        if (dropped && callback_copy) {
            callback_copy(1);
        }

        return success;
    }

    /**
     * @brief Pop up to max_count elements from the buffer
     * 
     * @param max_count Maximum number of elements to pop
     * @return Vector containing the popped elements
     */
    std::vector<T> pop(size_t max_count) {
        std::lock_guard<std::mutex> lock(mutex_);
        
        size_t to_read = std::min(max_count, size_);
        std::vector<T> result;
        result.reserve(to_read);

        for (size_t i = 0; i < to_read; ++i) {
            result.push_back(buffer_[read_pos_]);
            read_pos_ = (read_pos_ + 1) % capacity_;
        }
        size_ -= to_read;

        return result;
    }

    /**
     * @brief Pop all available elements from the buffer
     * 
     * @return Vector containing all elements
     */
    std::vector<T> pop_all() {
        std::lock_guard<std::mutex> lock(mutex_);
        
        std::vector<T> result;
        result.reserve(size_);

        while (size_ > 0) {
            result.push_back(buffer_[read_pos_]);
            read_pos_ = (read_pos_ + 1) % capacity_;
            --size_;
        }

        return result;
    }

    /**
     * @brief Pop a single element from the buffer
     * 
     * @return The element if available, std::nullopt otherwise
     */
    std::optional<T> pop_one() {
        std::lock_guard<std::mutex> lock(mutex_);
        
        if (size_ == 0) {
            return std::nullopt;
        }

        T value = buffer_[read_pos_];
        read_pos_ = (read_pos_ + 1) % capacity_;
        --size_;
        return value;
    }

    /**
     * @brief Get current number of elements in the buffer
     */
    size_t size() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return size_;
    }

    /**
     * @brief Check if buffer is empty
     */
    bool empty() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return size_ == 0;
    }

    /**
     * @brief Check if buffer is full
     */
    bool full() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return size_ >= capacity_;
    }

    /**
     * @brief Get buffer capacity
     */
    size_t capacity() const {
        return capacity_;
    }

    /**
     * @brief Get available space in buffer
     */
    size_t available_space() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return capacity_ - size_;
    }

    /**
     * @brief Get total number of bytes dropped due to overflow
     */
    size_t total_dropped() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return total_dropped_;
    }

    /**
     * @brief Clear all data from the buffer
     */
    void clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        read_pos_ = 0;
        write_pos_ = 0;
        size_ = 0;
    }

    /**
     * @brief Set or change the overflow callback
     */
    void set_overflow_callback(OverflowCallback callback) {
        std::lock_guard<std::mutex> lock(mutex_);
        overflow_callback_ = std::move(callback);
    }

private:
    std::vector<T> buffer_;
    size_t capacity_;
    size_t read_pos_ = 0;
    size_t write_pos_ = 0;
    size_t size_ = 0;
    size_t total_dropped_ = 0;
    mutable std::mutex mutex_;
    OverflowCallback overflow_callback_;
};

} // namespace threaded_serial
