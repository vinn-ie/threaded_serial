/**
 * @file ring_buffer_test.cpp
 * @brief Unit tests for the RingBuffer class
 *
 * Tests basic operations, edge cases, and thread-safety under concurrent load.
 */

#include <gtest/gtest.h>
#include <threaded_serial/ring_buffer.hpp>

#include <atomic>
#include <chrono>
#include <numeric>
#include <thread>
#include <vector>

using namespace threaded_serial;

class RingBufferTest : public ::testing::Test {
protected:
    std::atomic<size_t> overflow_count_{0};
    
    void SetUp() override {
        overflow_count_.store(0);
    }
};

// ============================================================================
// Basic Functionality
// ============================================================================

TEST_F(RingBufferTest, BasicPushPop) {
    RingBuffer<uint8_t> buffer(100);

    std::vector<uint8_t> data = {1, 2, 3, 4, 5};
    EXPECT_EQ(buffer.push(data.data(), data.size()), 5);
    EXPECT_EQ(buffer.size(), 5);

    auto popped = buffer.pop_all();
    EXPECT_EQ(popped, data);
    EXPECT_TRUE(buffer.empty());
}

TEST_F(RingBufferTest, OverflowCallback) {
    RingBuffer<uint8_t> buffer(10, [this](size_t dropped) {
        overflow_count_ += dropped;
    });

    std::vector<uint8_t> data(15, 0xFF);
    size_t written = buffer.push(data.data(), data.size());

    EXPECT_EQ(written, 10);
    EXPECT_EQ(overflow_count_.load(), 5);
    EXPECT_EQ(buffer.total_dropped(), 5);
}

TEST_F(RingBufferTest, WrapAround) {
    RingBuffer<uint8_t> buffer(10);

    std::vector<uint8_t> data1(8, 0xAA);
    buffer.push(data1.data(), data1.size());
    buffer.pop(5);

    std::vector<uint8_t> data2(6, 0xBB);
    buffer.push(data2.data(), data2.size());

    auto result = buffer.pop_all();
    EXPECT_EQ(result.size(), 9);
    
    for (size_t i = 0; i < 3; i++) {
        EXPECT_EQ(result[i], 0xAA);
    }
    for (size_t i = 3; i < 9; i++) {
        EXPECT_EQ(result[i], 0xBB);
    }
}

TEST_F(RingBufferTest, SingleByteOperations) {
    RingBuffer<uint8_t> buffer(3);

    EXPECT_TRUE(buffer.push(0xAA));
    EXPECT_TRUE(buffer.push(0xBB));
    EXPECT_TRUE(buffer.push(0xCC));
    EXPECT_FALSE(buffer.push(0xDD));

    EXPECT_EQ(buffer.pop_one().value(), 0xAA);
    EXPECT_EQ(buffer.pop_one().value(), 0xBB);
    EXPECT_EQ(buffer.pop_one().value(), 0xCC);
    EXPECT_FALSE(buffer.pop_one().has_value());
}

// ============================================================================
// Edge Cases
// ============================================================================

TEST_F(RingBufferTest, ZeroCapacity) {
    RingBuffer<uint8_t> buffer(0);
    
    EXPECT_EQ(buffer.capacity(), 0);
    EXPECT_TRUE(buffer.empty());
    EXPECT_TRUE(buffer.full());
}

TEST_F(RingBufferTest, SingleCapacity) {
    RingBuffer<uint8_t> buffer(1);
    
    EXPECT_TRUE(buffer.push(0xAA));
    EXPECT_TRUE(buffer.full());
    EXPECT_FALSE(buffer.push(0xBB));
    
    EXPECT_EQ(buffer.pop_one().value(), 0xAA);
    EXPECT_TRUE(buffer.empty());
}

// ============================================================================
// Concurrent Stress Test
// ============================================================================

TEST_F(RingBufferTest, MultiProducerMultiConsumer) {
    constexpr size_t BUFFER_SIZE = 8192;
    constexpr size_t NUM_PRODUCERS = 4;
    constexpr size_t NUM_CONSUMERS = 4;
    constexpr size_t BYTES_PER_PRODUCER = 250000;

    RingBuffer<uint8_t> buffer(BUFFER_SIZE, [this](size_t dropped) {
        overflow_count_ += dropped;
    });

    std::atomic<size_t> bytes_produced{0};
    std::atomic<size_t> bytes_consumed{0};
    std::atomic<size_t> producers_done{0};

    std::vector<std::thread> producers;
    for (size_t p = 0; p < NUM_PRODUCERS; p++) {
        producers.emplace_back([&, p]() {
            std::vector<uint8_t> chunk(48, static_cast<uint8_t>(p + 1));

            size_t produced = 0;
            while (produced < BYTES_PER_PRODUCER) {
                size_t written = buffer.push(chunk.data(), chunk.size());
                produced += written;
                bytes_produced += written;

                if (written == 0) {
                    std::this_thread::yield();
                }
            }
            producers_done++;
        });
    }

    std::vector<std::thread> consumers;
    for (size_t c = 0; c < NUM_CONSUMERS; c++) {
        consumers.emplace_back([&]() {
            while (producers_done < NUM_PRODUCERS || !buffer.empty()) {
                auto data = buffer.pop(64);
                bytes_consumed += data.size();

                if (data.empty()) {
                    std::this_thread::yield();
                }
            }
        });
    }

    for (auto& t : producers) t.join();
    for (auto& t : consumers) t.join();

    std::cout << "MPMC: Produced=" << bytes_produced.load()
              << " Consumed=" << bytes_consumed.load()
              << " Dropped=" << buffer.total_dropped() << std::endl;

    EXPECT_EQ(bytes_produced.load(), bytes_consumed.load());
    EXPECT_TRUE(buffer.empty());
}

TEST_F(RingBufferTest, ClearUnderLoad) {
    constexpr size_t BUFFER_SIZE = 1024;
    RingBuffer<uint8_t> buffer(BUFFER_SIZE);
    std::atomic<bool> stop{false};
    std::atomic<size_t> clear_count{0};

    std::thread producer([&]() {
        std::vector<uint8_t> chunk(64, 0xFF);
        while (!stop) {
            buffer.push(chunk.data(), chunk.size());
        }
    });

    std::thread consumer([&]() {
        while (!stop) {
            buffer.pop(32);
        }
    });

    std::thread clearer([&]() {
        while (!stop) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            buffer.clear();
            clear_count++;
        }
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    stop = true;

    producer.join();
    consumer.join();
    clearer.join();

    std::cout << "Clear under load: " << clear_count << " clears" << std::endl;
    SUCCEED();
}

// ============================================================================
// Bulk Operations
// ============================================================================

TEST_F(RingBufferTest, BulkPushWrapAround) {
    RingBuffer<uint8_t> buffer(100);

    std::vector<uint8_t> initial(80, 0xAA);
    buffer.push(initial.data(), initial.size());
    buffer.pop(60);

    std::vector<uint8_t> wrap_data(50, 0xBB);
    EXPECT_EQ(buffer.push(wrap_data.data(), wrap_data.size()), 50);
    EXPECT_EQ(buffer.size(), 70);

    auto result = buffer.pop_all();
    ASSERT_EQ(result.size(), 70);
    
    for (size_t i = 0; i < 20; i++) {
        EXPECT_EQ(result[i], 0xAA);
    }
    for (size_t i = 20; i < 70; i++) {
        EXPECT_EQ(result[i], 0xBB);
    }
}

TEST_F(RingBufferTest, BulkPushDataIntegrity) {
    RingBuffer<uint8_t> buffer(1024);

    std::vector<uint8_t> data(256);
    std::iota(data.begin(), data.end(), 0);

    buffer.push(data.data(), data.size());
    auto result = buffer.pop_all();

    ASSERT_EQ(result.size(), 256);
    for (size_t i = 0; i < 256; i++) {
        EXPECT_EQ(result[i], static_cast<uint8_t>(i));
    }
}

// ============================================================================
// Callback Outside Lock Verification
// ============================================================================

TEST_F(RingBufferTest, OverflowCallbackOutsideLock) {
    std::atomic<bool> callback_succeeded{false};

    RingBuffer<uint8_t> buffer(10, [&](size_t) {
        // If called outside lock, we can access buffer without deadlock
        size_t size = buffer.size();
        callback_succeeded = (size == 10);
    });

    std::vector<uint8_t> data(15, 0xFF);
    buffer.push(data.data(), data.size());

    EXPECT_TRUE(callback_succeeded.load());
}

TEST_F(RingBufferTest, SinglePushOverflowCallbackOutsideLock) {
    std::atomic<bool> callback_can_access{false};

    RingBuffer<uint8_t> buffer(5, [&](size_t) {
        callback_can_access = buffer.full();
    });

    for (int i = 0; i < 5; i++) {
        buffer.push(static_cast<uint8_t>(i));
    }
    buffer.push(static_cast<uint8_t>(99));

    EXPECT_TRUE(callback_can_access.load());
}
