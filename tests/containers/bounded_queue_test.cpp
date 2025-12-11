#include <trlc/threadsafe/containers/bounded_queue.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

using namespace trlc::threadsafe::containers;
using namespace trlc::threadsafe::core;
using trlc::threadsafe::StatusCode;
using namespace std::chrono_literals;

namespace
{

// ============================================================================
// Basic Operations Tests
// ============================================================================

TEST(BoundedQueueBasicTest, DefaultConstruction)
{
    BoundedQueue<int, 8> queue;

    EXPECT_EQ(queue.size(), 0);
    EXPECT_TRUE(queue.empty());
    EXPECT_FALSE(queue.full());
    EXPECT_EQ(queue.capacity(), 8);
}

TEST(BoundedQueueBasicTest, PushSingleElement)
{
    BoundedQueue<int, 4> queue;

    auto result = queue.tryPush(42);

    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(queue.size(), 1);
    EXPECT_FALSE(queue.empty());
    EXPECT_FALSE(queue.full());
}

TEST(BoundedQueueBasicTest, PopSingleElement)
{
    BoundedQueue<int, 4> queue;
    queue.tryPush(42);

    auto result = queue.tryPop();

    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), 42);
    EXPECT_EQ(queue.size(), 0);
    EXPECT_TRUE(queue.empty());
}

TEST(BoundedQueueBasicTest, PushUntilFull)
{
    BoundedQueue<int, 4, OverflowPolicy::Fail> queue;

    for (int i = 0; i < 4; ++i) {
        auto result = queue.tryPush(i);
        EXPECT_TRUE(result.isOk()) << "Failed at index " << i;
    }

    EXPECT_EQ(queue.size(), 4);
    EXPECT_TRUE(queue.full());

    // Next push should fail
    auto result = queue.tryPush(999);
    EXPECT_FALSE(result.isOk());
    EXPECT_EQ(result.error(), StatusCode::unavailable);
}

TEST(BoundedQueueBasicTest, PopUntilEmpty)
{
    BoundedQueue<int, 4> queue;

    // Fill queue
    for (int i = 0; i < 4; ++i) {
        queue.tryPush(i);
    }

    // Pop all elements
    for (int i = 0; i < 4; ++i) {
        auto result = queue.tryPop();
        EXPECT_TRUE(result.isOk());
        EXPECT_EQ(result.value(), i);
    }

    EXPECT_TRUE(queue.empty());

    // Next pop should fail
    auto result = queue.tryPop();
    EXPECT_FALSE(result.isOk());
    EXPECT_EQ(result.error(), StatusCode::unavailable);
}

TEST(BoundedQueueBasicTest, SizeTrackingAccuracy)
{
    BoundedQueue<int, 8> queue;

    EXPECT_EQ(queue.size(), 0);

    queue.tryPush(1);
    EXPECT_EQ(queue.size(), 1);

    queue.tryPush(2);
    queue.tryPush(3);
    EXPECT_EQ(queue.size(), 3);

    queue.tryPop();
    EXPECT_EQ(queue.size(), 2);

    queue.tryPop();
    queue.tryPop();
    EXPECT_EQ(queue.size(), 0);
}

TEST(BoundedQueueBasicTest, FIFOOrdering)
{
    BoundedQueue<int, 8> queue;

    // Push sequence
    for (int i = 0; i < 5; ++i) {
        queue.tryPush(i * 10);
    }

    // Pop and verify order
    for (int i = 0; i < 5; ++i) {
        auto result = queue.tryPop();
        EXPECT_TRUE(result.isOk());
        EXPECT_EQ(result.value(), i * 10);
    }
}

TEST(BoundedQueueBasicTest, MoveOnlyType)
{
    BoundedQueue<std::unique_ptr<int>, 4> queue;

    auto ptr = std::make_unique<int>(42);
    auto result = queue.tryPush(std::move(ptr));

    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(ptr, nullptr);  // Moved from

    auto pop_result = queue.tryPop();
    EXPECT_TRUE(pop_result.isOk());
    EXPECT_EQ(*pop_result.value(), 42);
}

TEST(BoundedQueueBasicTest, WrapAroundBehavior)
{
    BoundedQueue<int, 4> queue;

    // Fill queue
    for (int i = 0; i < 4; ++i) {
        queue.tryPush(i);
    }

    // Pop 2 elements (head advances)
    queue.tryPop();
    queue.tryPop();

    // Push 2 elements (tail wraps around)
    queue.tryPush(100);
    queue.tryPush(101);

    // Verify content: [2, 3, 100, 101]
    EXPECT_EQ(queue.size(), 4);
    EXPECT_EQ(queue.tryPop().value(), 2);
    EXPECT_EQ(queue.tryPop().value(), 3);
    EXPECT_EQ(queue.tryPop().value(), 100);
    EXPECT_EQ(queue.tryPop().value(), 101);
}

// ============================================================================
// Overflow Policy Tests
// ============================================================================

// --- Block Policy ---

TEST(BoundedQueueBlockPolicyTest, PushBlocksWhenFull)
{
    BoundedQueue<int, 2, OverflowPolicy::Block> queue;

    // Fill queue
    queue.tryPush(1);
    queue.tryPush(2);

    std::atomic<bool> push_started{false};
    std::atomic<bool> push_completed{false};

    // Producer thread - will block
    std::thread producer([&] {
        push_started = true;
        auto result = queue.push(3);  // Blocks until consumer pops
        push_completed = true;
        EXPECT_TRUE(result.isOk());
    });

    // Wait for producer to start
    while (!push_started) {
        std::this_thread::yield();
    }
    std::this_thread::sleep_for(50ms);
    EXPECT_FALSE(push_completed);  // Still blocked

    // Consumer pops - unblocks producer
    queue.tryPop();

    producer.join();
    EXPECT_TRUE(push_completed);
}

TEST(BoundedQueueBlockPolicyTest, PopBlocksWhenEmpty)
{
    BoundedQueue<int, 4, OverflowPolicy::Block> queue;

    std::atomic<bool> pop_started{false};
    std::atomic<bool> pop_completed{false};
    std::atomic<int> popped_value{-1};

    // Consumer thread - will block
    std::thread consumer([&] {
        pop_started = true;
        auto result = queue.pop();  // Blocks until producer pushes
        pop_completed = true;
        popped_value = result.value();
    });

    // Wait for consumer to start
    while (!pop_started) {
        std::this_thread::yield();
    }
    std::this_thread::sleep_for(50ms);
    EXPECT_FALSE(pop_completed);  // Still blocked

    // Producer pushes - unblocks consumer
    queue.tryPush(42);

    consumer.join();
    EXPECT_TRUE(pop_completed);
    EXPECT_EQ(popped_value, 42);
}

TEST(BoundedQueueBlockPolicyTest, PushForTimeout)
{
    BoundedQueue<int, 2, OverflowPolicy::Block> queue;

    // Fill queue
    queue.tryPush(1);
    queue.tryPush(2);

    auto start = std::chrono::steady_clock::now();
    auto result = queue.pushFor(3, 50ms);
    auto elapsed = std::chrono::steady_clock::now() - start;

    EXPECT_FALSE(result.isOk());
    EXPECT_EQ(result.error(), StatusCode::deadline_exceeded);
    EXPECT_GE(elapsed, 45ms);  // Allow 5ms tolerance
    EXPECT_LE(elapsed, 70ms);  // Allow 20ms tolerance
}

// --- Fail Policy ---

TEST(BoundedQueueFailPolicyTest, PushFailsWhenFull)
{
    BoundedQueue<int, 2, OverflowPolicy::Fail> queue;

    // Fill queue
    EXPECT_TRUE(queue.push(1).isOk());
    EXPECT_TRUE(queue.push(2).isOk());

    // Next push fails immediately with resource_exhausted
    auto result = queue.push(3);
    EXPECT_FALSE(result.isOk());
    EXPECT_EQ(result.error(), StatusCode::resource_exhausted);

    // Queue still contains original elements
    EXPECT_EQ(queue.size(), 2);
    EXPECT_EQ(queue.tryPop().value(), 1);
    EXPECT_EQ(queue.tryPop().value(), 2);
}

TEST(BoundedQueueFailPolicyTest, PushFailsImmediately)
{
    BoundedQueue<int, 2, OverflowPolicy::Fail> queue;

    queue.push(1);
    queue.push(2);

    // Fail policy returns resource_exhausted immediately
    auto result1 = queue.push(3);
    auto result2 = queue.push(4);

    EXPECT_FALSE(result1.isOk());
    EXPECT_FALSE(result2.isOk());
    EXPECT_EQ(result1.error(), StatusCode::resource_exhausted);
    EXPECT_EQ(result2.error(), StatusCode::resource_exhausted);
}

TEST(BoundedQueueFailPolicyTest, NoBlockingOnFailPolicy)
{
    BoundedQueue<int, 2, OverflowPolicy::Fail> queue;

    queue.tryPush(1);
    queue.tryPush(2);

    auto start = std::chrono::steady_clock::now();
    auto result = queue.push(3);  // Should return immediately
    auto elapsed = std::chrono::steady_clock::now() - start;

    EXPECT_FALSE(result.isOk());
    EXPECT_LT(elapsed, 10ms);  // Should be nearly instant
}

// --- DropNewest Policy ---

TEST(BoundedQueueDropNewestTest, DropsIncomingWhenFull)
{
    BoundedQueue<int, 4, OverflowPolicy::DropNewest> queue;

    // Fill with [0, 1, 2, 3]
    for (int i = 0; i < 4; ++i) {
        queue.push(i);
    }

    // Try to push 10, 11, 12 - should be silently dropped
    EXPECT_TRUE(queue.push(10).isOk());
    EXPECT_TRUE(queue.push(11).isOk());
    EXPECT_TRUE(queue.push(12).isOk());

    // Queue still contains original [0, 1, 2, 3]
    EXPECT_EQ(queue.size(), 4);
    EXPECT_EQ(queue.tryPop().value(), 0);
    EXPECT_EQ(queue.tryPop().value(), 1);
    EXPECT_EQ(queue.tryPop().value(), 2);
    EXPECT_EQ(queue.tryPop().value(), 3);
}

TEST(BoundedQueueDropNewestTest, NormalOperationWhenNotFull)
{
    BoundedQueue<int, 4, OverflowPolicy::DropNewest> queue;

    queue.push(1);
    queue.push(2);

    EXPECT_EQ(queue.size(), 2);
    EXPECT_EQ(queue.tryPop().value(), 1);
    EXPECT_EQ(queue.tryPop().value(), 2);
}

TEST(BoundedQueueDropNewestTest, ReturnsOkEvenWhenDropping)
{
    BoundedQueue<int, 2, OverflowPolicy::DropNewest> queue;

    queue.push(1);
    queue.push(2);

    // These return ok() even though data is dropped
    auto result1 = queue.push(3);
    auto result2 = queue.push(4);

    EXPECT_TRUE(result1.isOk());
    EXPECT_TRUE(result2.isOk());
}

// --- DropOldest Policy ---

TEST(BoundedQueueDropOldestTest, DropsOldestWhenFull)
{
    BoundedQueue<int, 4, OverflowPolicy::DropOldest> queue;

    // Fill with [0, 1, 2, 3]
    for (int i = 0; i < 4; ++i) {
        queue.push(i);
    }

    // Push 10 - should drop 0, queue becomes [1, 2, 3, 10]
    queue.push(10);
    EXPECT_EQ(queue.size(), 4);

    // Push 11 - should drop 1, queue becomes [2, 3, 10, 11]
    queue.push(11);
    EXPECT_EQ(queue.size(), 4);

    // Verify: [2, 3, 10, 11]
    EXPECT_EQ(queue.tryPop().value(), 2);
    EXPECT_EQ(queue.tryPop().value(), 3);
    EXPECT_EQ(queue.tryPop().value(), 10);
    EXPECT_EQ(queue.tryPop().value(), 11);
}

TEST(BoundedQueueDropOldestTest, RealTimeSensorDataPattern)
{
    BoundedQueue<double, 4, OverflowPolicy::DropOldest> sensor_queue;

    // Simulate streaming sensor readings
    std::vector<double> readings = {20.5, 21.0, 21.5, 22.0, 22.5, 23.0, 23.5};

    for (double reading : readings) {
        sensor_queue.push(reading);
    }

    // Queue should contain last 4 readings
    EXPECT_EQ(sensor_queue.size(), 4);
    EXPECT_EQ(sensor_queue.tryPop().value(), 22.0);
    EXPECT_EQ(sensor_queue.tryPop().value(), 22.5);
    EXPECT_EQ(sensor_queue.tryPop().value(), 23.0);
    EXPECT_EQ(sensor_queue.tryPop().value(), 23.5);
}

TEST(BoundedQueueDropOldestTest, OverwriteAliasWorks)
{
    BoundedQueue<int, 2, OverflowPolicy::Overwrite> queue;

    queue.push(1);
    queue.push(2);
    queue.push(3);  // Drops 1

    EXPECT_EQ(queue.size(), 2);
    EXPECT_EQ(queue.tryPop().value(), 2);
    EXPECT_EQ(queue.tryPop().value(), 3);
}

// ============================================================================
// MPMC Stress Tests
// ============================================================================

TEST(BoundedQueueMPMCTest, TwoProducersOneConsumer)
{
    BoundedQueue<int, 16> queue;
    constexpr int items_per_producer = 100;
    std::atomic<int> consumed_count{0};

    // 2 producers
    auto producer = [&](int id) {
        for (int i = 0; i < items_per_producer; ++i) {
            queue.push(id * 1000 + i);
        }
    };

    std::thread p1(producer, 1);
    std::thread p2(producer, 2);

    // 1 consumer
    std::thread consumer([&] {
        for (int i = 0; i < items_per_producer * 2; ++i) {
            auto result = queue.pop();
            EXPECT_TRUE(result.isOk());
            consumed_count++;
        }
    });

    p1.join();
    p2.join();
    consumer.join();

    EXPECT_EQ(consumed_count, items_per_producer * 2);
    EXPECT_TRUE(queue.empty());
}

TEST(BoundedQueueMPMCTest, OneProducerTwoConsumers)
{
    BoundedQueue<int, 16> queue;
    constexpr int total_items = 200;
    std::atomic<int> consumed_count{0};

    // 1 producer
    std::thread producer([&] {
        for (int i = 0; i < total_items; ++i) {
            queue.push(i);
        }
    });

    // 2 consumers
    auto consumer = [&] {
        while (consumed_count < total_items) {
            auto result = queue.tryPop();
            if (result.isOk()) {
                consumed_count++;
            } else {
                std::this_thread::yield();
            }
        }
    };

    std::thread c1(consumer);
    std::thread c2(consumer);

    producer.join();
    c1.join();
    c2.join();

    EXPECT_EQ(consumed_count, total_items);
    EXPECT_TRUE(queue.empty());
}

TEST(BoundedQueueMPMCTest, FourProducersFourConsumers)
{
    BoundedQueue<int, 32> queue;
    constexpr int items_per_producer = 500;
    constexpr int total_items = items_per_producer * 4;
    std::atomic<int> produced{0};
    std::atomic<int> consumed{0};
    std::atomic<bool> producers_done{false};

    // 4 producers
    auto producer = [&](int id) {
        for (int i = 0; i < items_per_producer; ++i) {
            queue.push(id * 10000 + i);
            produced++;
        }
    };

    std::vector<std::thread> producers;
    producers.reserve(4);
    for (int i = 0; i < 4; ++i) {
        producers.emplace_back(producer, i);
    }

    // 4 consumers - consume until all items received
    auto consumer = [&] {
        while (true) {
            auto result = queue.tryPop();
            if (result.isOk()) {
                consumed++;
            } else if (producers_done && queue.empty()) {
                // All producers done and queue empty, exit
                break;
            } else {
                // Queue empty but producers still working, yield
                std::this_thread::yield();
            }
        }
    };

    std::vector<std::thread> consumers;
    consumers.reserve(4);
    for (int i = 0; i < 4; ++i) {
        consumers.emplace_back(consumer);
    }

    // Wait for producers to finish
    for (auto& t : producers) {
        t.join();
    }
    producers_done = true;

    // Wait for consumers to finish
    for (auto& t : consumers) {
        t.join();
    }

    EXPECT_EQ(produced, total_items);
    EXPECT_EQ(consumed, total_items);
    EXPECT_TRUE(queue.empty());
}

TEST(BoundedQueueMPMCTest, HighContentionSmallQueue)
{
    BoundedQueue<int, 4> queue;  // Small queue = high contention
    constexpr int ops_per_thread = 1000;
    std::atomic<int> push_count{0};
    std::atomic<int> pop_count{0};

    // 4 producers competing
    auto producer = [&] {
        for (int i = 0; i < ops_per_thread; ++i) {
            queue.push(i);
            push_count++;
        }
    };

    // 4 consumers competing
    auto consumer = [&] {
        int local_count = 0;
        while (local_count < ops_per_thread) {
            auto result = queue.tryPop();
            if (result.isOk()) {
                local_count++;
                pop_count++;
            }
        }
    };

    std::vector<std::thread> threads;
    for (int i = 0; i < 4; ++i)
        threads.emplace_back(producer);
    for (int i = 0; i < 4; ++i)
        threads.emplace_back(consumer);

    for (auto& t : threads)
        t.join();

    EXPECT_EQ(push_count, ops_per_thread * 4);
    EXPECT_EQ(pop_count, ops_per_thread * 4);
}

TEST(BoundedQueueMPMCTest, NoLostUpdates)
{
    BoundedQueue<int, 64> queue;
    constexpr int total_items = 10000;
    std::vector<std::atomic<bool>> produced(total_items);
    std::vector<std::atomic<bool>> consumed(total_items);

    for (auto& flag : produced)
        flag = false;
    for (auto& flag : consumed)
        flag = false;

    // Producer
    std::thread producer([&] {
        for (int i = 0; i < total_items; ++i) {
            queue.push(i);
            produced[i] = true;
        }
    });

    // Consumer
    std::thread consumer([&] {
        for (int i = 0; i < total_items; ++i) {
            auto result = queue.pop();
            EXPECT_TRUE(result.isOk());
            int value = result.value();
            EXPECT_GE(value, 0);
            EXPECT_LT(value, total_items);
            consumed[value] = true;
        }
    });

    producer.join();
    consumer.join();

    // Verify all items produced and consumed exactly once
    for (int i = 0; i < total_items; ++i) {
        EXPECT_TRUE(produced[i]) << "Item " << i << " not produced";
        EXPECT_TRUE(consumed[i]) << "Item " << i << " not consumed";
    }
}

// ============================================================================
// Timeout Tests
// ============================================================================

TEST(BoundedQueueTimeoutTest, PushForSuccessBeforeTimeout)
{
    BoundedQueue<int, 2, OverflowPolicy::Block> queue;

    queue.tryPush(1);
    queue.tryPush(2);  // Full

    // Consumer will pop after 20ms
    std::thread consumer([&] {
        std::this_thread::sleep_for(20ms);
        queue.tryPop();
    });

    // Push with 100ms timeout - should succeed
    auto start = std::chrono::steady_clock::now();
    auto result = queue.pushFor(3, 100ms);
    auto elapsed = std::chrono::steady_clock::now() - start;

    consumer.join();

    EXPECT_TRUE(result.isOk());
    EXPECT_GE(elapsed, 20ms);
    EXPECT_LT(elapsed, 50ms);
}

TEST(BoundedQueueTimeoutTest, PopForSuccessBeforeTimeout)
{
    BoundedQueue<int, 4, OverflowPolicy::Block> queue;

    // Producer will push after 20ms
    std::thread producer([&] {
        std::this_thread::sleep_for(20ms);
        queue.tryPush(42);
    });

    // Pop with 100ms timeout - should succeed
    auto start = std::chrono::steady_clock::now();
    auto result = queue.popFor(100ms);
    auto elapsed = std::chrono::steady_clock::now() - start;

    producer.join();

    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), 42);
    EXPECT_GE(elapsed, 20ms);
    EXPECT_LT(elapsed, 50ms);
}

TEST(BoundedQueueTimeoutTest, PopForTimeoutAccuracy)
{
    BoundedQueue<int, 4> queue;  // Empty queue

    auto start = std::chrono::steady_clock::now();
    auto result = queue.popFor(50ms);
    auto elapsed = std::chrono::steady_clock::now() - start;

    EXPECT_FALSE(result.isOk());
    EXPECT_EQ(result.error(), StatusCode::deadline_exceeded);
    EXPECT_GE(elapsed, 40ms);  // Allow 10ms early tolerance
    EXPECT_LE(elapsed, 80ms);  // Allow 30ms late tolerance
}

TEST(BoundedQueueTimeoutTest, ZeroTimeout)
{
    BoundedQueue<int, 4, OverflowPolicy::Block> queue;

    // Push with 0ms timeout should fail immediately if full
    queue.tryPush(1);
    queue.tryPush(2);
    queue.tryPush(3);
    queue.tryPush(4);

    auto result = queue.pushFor(5, 0ms);

    EXPECT_FALSE(result.isOk());
    EXPECT_EQ(result.error(), StatusCode::deadline_exceeded);
}

TEST(BoundedQueueTimeoutTest, VeryShortTimeout)
{
    BoundedQueue<int, 2, OverflowPolicy::Block> queue;

    queue.tryPush(1);
    queue.tryPush(2);

    auto result = queue.pushFor(3, 1ms);

    // Should timeout quickly
    EXPECT_FALSE(result.isOk());
}

// ============================================================================
// Edge Cases
// ============================================================================

TEST(BoundedQueueEdgeCaseTest, MinimumCapacity)
{
    BoundedQueue<int, 2> queue;

    EXPECT_EQ(queue.capacity(), 2);

    queue.tryPush(1);
    queue.tryPush(2);
    EXPECT_TRUE(queue.full());

    EXPECT_EQ(queue.tryPop().value(), 1);
    EXPECT_EQ(queue.tryPop().value(), 2);
}

TEST(BoundedQueueEdgeCaseTest, LargeCapacity)
{
    BoundedQueue<int, 1024> queue;

    EXPECT_EQ(queue.capacity(), 1024);

    // Fill half
    for (int i = 0; i < 512; ++i) {
        queue.tryPush(i);
    }

    EXPECT_EQ(queue.size(), 512);
    EXPECT_FALSE(queue.full());
}

TEST(BoundedQueueEdgeCaseTest, StringType)
{
    BoundedQueue<std::string, 4> queue;

    queue.tryPush("hello");
    queue.tryPush("world");

    auto result = queue.tryPop();
    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), "hello");
}

TEST(BoundedQueueEdgeCaseTest, ComplexType)
{
    struct Data {
        int id;
        std::string name;
        std::vector<int> values;
    };

    BoundedQueue<Data, 4> queue;

    Data d1{1, "first", {1, 2, 3}};
    queue.tryPush(d1);

    auto result = queue.tryPop();
    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value().id, 1);
    EXPECT_EQ(result.value().name, "first");
    EXPECT_EQ(result.value().values.size(), 3);
}

TEST(BoundedQueueEdgeCaseTest, PushPopAlternating)
{
    BoundedQueue<int, 4> queue;

    for (int i = 0; i < 100; ++i) {
        queue.tryPush(i);
        auto result = queue.tryPop();
        EXPECT_TRUE(result.isOk());
        EXPECT_EQ(result.value(), i);
    }

    EXPECT_TRUE(queue.empty());
}

TEST(BoundedQueueEdgeCaseTest, RapidPushPopCycles)
{
    BoundedQueue<int, 8> queue;

    for (int cycle = 0; cycle < 10; ++cycle) {
        // Fill
        for (int i = 0; i < 8; ++i) {
            queue.tryPush(cycle * 100 + i);
        }
        EXPECT_TRUE(queue.full());

        // Empty
        for (int i = 0; i < 8; ++i) {
            auto result = queue.tryPop();
            EXPECT_EQ(result.value(), cycle * 100 + i);
        }
        EXPECT_TRUE(queue.empty());
    }
}

}  // namespace
