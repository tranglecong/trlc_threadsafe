#include <trlc/threadsafe/containers/unbounded_queue.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <string>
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

TEST(UnboundedQueueBasicTest, DefaultConstruction)
{
    UnboundedQueue<int> queue;

    EXPECT_EQ(queue.size(), 0);
    EXPECT_TRUE(queue.empty());
}

TEST(UnboundedQueueBasicTest, PushSingleElement)
{
    UnboundedQueue<int> queue;

    auto result = queue.push(42);

    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(queue.size(), 1);
    EXPECT_FALSE(queue.empty());
}

TEST(UnboundedQueueBasicTest, PopSingleElement)
{
    UnboundedQueue<int> queue;
    queue.push(42);

    auto result = queue.tryPop();

    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), 42);
    EXPECT_EQ(queue.size(), 0);
    EXPECT_TRUE(queue.empty());
}

TEST(UnboundedQueueBasicTest, TryPopEmptyQueue)
{
    UnboundedQueue<int> queue;

    auto result = queue.tryPop();

    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error(), StatusCode::unavailable);
}

TEST(UnboundedQueueBasicTest, PushMultipleElements)
{
    UnboundedQueue<int> queue;

    for (int i = 0; i < 100; ++i) {
        auto result = queue.push(i);
        EXPECT_TRUE(result.isOk());
    }

    EXPECT_EQ(queue.size(), 100);
}

TEST(UnboundedQueueBasicTest, SizeTrackingAccuracy)
{
    UnboundedQueue<int> queue;

    EXPECT_EQ(queue.size(), 0);

    queue.push(1);
    EXPECT_EQ(queue.size(), 1);

    queue.push(2);
    queue.push(3);
    EXPECT_EQ(queue.size(), 3);

    queue.tryPop();
    EXPECT_EQ(queue.size(), 2);

    queue.tryPop();
    queue.tryPop();
    EXPECT_EQ(queue.size(), 0);
}

TEST(UnboundedQueueBasicTest, FIFOOrdering)
{
    UnboundedQueue<int> queue;

    // Push sequence
    for (int i = 0; i < 10; ++i) {
        queue.push(i * 10);
    }

    // Pop and verify order
    for (int i = 0; i < 10; ++i) {
        auto result = queue.tryPop();
        EXPECT_TRUE(result.isOk());
        EXPECT_EQ(result.value(), i * 10);
    }
}

TEST(UnboundedQueueBasicTest, MoveOnlyType)
{
    UnboundedQueue<std::unique_ptr<int>> queue;

    auto ptr = std::make_unique<int>(42);
    auto result = queue.push(std::move(ptr));

    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(ptr, nullptr);  // Moved from

    auto pop_result = queue.tryPop();
    EXPECT_TRUE(pop_result.isOk());
    EXPECT_EQ(*pop_result.value(), 42);
}

TEST(UnboundedQueueBasicTest, DynamicGrowth)
{
    UnboundedQueue<int> queue;

    // Push large number of elements (tests dynamic growth)
    constexpr int count = 10000;
    for (int i = 0; i < count; ++i) {
        auto result = queue.push(i);
        EXPECT_TRUE(result.isOk());
    }

    EXPECT_EQ(queue.size(), count);

    // Verify all elements
    for (int i = 0; i < count; ++i) {
        auto result = queue.tryPop();
        EXPECT_TRUE(result.isOk());
        EXPECT_EQ(result.value(), i);
    }

    EXPECT_TRUE(queue.empty());
}

// ============================================================================
// Blocking Operations Tests
// ============================================================================

TEST(UnboundedQueueBlockingTest, PopBlocksWhenEmpty)
{
    UnboundedQueue<int> queue;
    std::atomic<bool> consumer_blocked{false};
    std::atomic<bool> value_received{false};

    // Consumer thread - will block
    std::thread consumer([&] {
        consumer_blocked = true;
        auto result = queue.pop();
        value_received = true;
        EXPECT_TRUE(result.isOk());
        EXPECT_EQ(result.value(), 42);
    });

    // Wait for consumer to block
    std::this_thread::sleep_for(50ms);
    EXPECT_TRUE(consumer_blocked);
    EXPECT_FALSE(value_received);

    // Producer pushes - unblocks consumer
    queue.push(42);

    consumer.join();
    EXPECT_TRUE(value_received);
}

TEST(UnboundedQueueBlockingTest, PopForTimeout)
{
    UnboundedQueue<int> queue;

    auto start = std::chrono::steady_clock::now();
    auto result = queue.popFor(50ms);
    auto elapsed = std::chrono::steady_clock::now() - start;

    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error(), StatusCode::deadline_exceeded);
    EXPECT_GE(elapsed, 40ms);  // Allow 10ms early
    EXPECT_LE(elapsed, 80ms);  // Allow 30ms late
}

TEST(UnboundedQueueBlockingTest, PopForSuccessBeforeTimeout)
{
    UnboundedQueue<int> queue;

    // Producer pushes after 20ms
    std::thread producer([&] {
        std::this_thread::sleep_for(20ms);
        queue.push(99);
    });

    auto result = queue.popFor(100ms);

    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), 99);

    producer.join();
}

// ============================================================================
// MPMC (Multi-Producer Multi-Consumer) Tests
// ============================================================================

TEST(UnboundedQueueMPMCTest, TwoProducersOneConsumer)
{
    UnboundedQueue<int> queue;
    constexpr int items_per_producer = 100;
    std::atomic<int> consumed{0};

    // 2 producers
    auto producer = [&](int start_value) {
        for (int i = 0; i < items_per_producer; ++i) {
            queue.push(start_value + i);
        }
    };

    std::thread p1(producer, 0);
    std::thread p2(producer, 1000);

    // 1 consumer
    std::thread consumer([&] {
        for (int i = 0; i < items_per_producer * 2; ++i) {
            auto result = queue.pop();
            EXPECT_TRUE(result.isOk());
            consumed++;
        }
    });

    p1.join();
    p2.join();
    consumer.join();

    EXPECT_EQ(consumed, items_per_producer * 2);
    EXPECT_TRUE(queue.empty());
}

TEST(UnboundedQueueMPMCTest, OneProducerTwoConsumers)
{
    UnboundedQueue<int> queue;
    constexpr int total_items = 200;
    std::atomic<int> consumed{0};

    // 1 producer
    std::thread producer([&] {
        for (int i = 0; i < total_items; ++i) {
            queue.push(i);
        }
    });

    // 2 consumers
    auto consumer = [&] {
        while (consumed < total_items) {
            auto result = queue.tryPop();
            if (result.isOk()) {
                consumed++;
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

    EXPECT_EQ(consumed, total_items);
}

TEST(UnboundedQueueMPMCTest, FourProducersFourConsumers)
{
    UnboundedQueue<int> queue;
    constexpr int items_per_producer = 500;
    constexpr int total_items = items_per_producer * 4;

    std::atomic<int> produced{0};
    std::atomic<int> consumed{0};
    std::atomic<bool> producers_done{false};

    // 4 producers
    std::vector<std::thread> producers;
    producers.reserve(4);

    for (int p = 0; p < 4; ++p) {
        producers.emplace_back([&, p] {
            for (int i = 0; i < items_per_producer; ++i) {
                queue.push(p * items_per_producer + i);
                produced++;
            }
        });
    }

    // 4 consumers
    std::vector<std::thread> consumers;
    consumers.reserve(4);

    for (int c = 0; c < 4; ++c) {
        consumers.emplace_back([&] {
            while (true) {
                auto result = queue.tryPop();
                if (result.isOk()) {
                    consumed++;
                } else if (producers_done && queue.empty()) {
                    break;
                } else {
                    std::this_thread::yield();
                }
            }
        });
    }

    // Wait for producers
    for (auto& t : producers) {
        t.join();
    }
    producers_done = true;

    // Wait for consumers
    for (auto& t : consumers) {
        t.join();
    }

    EXPECT_EQ(produced, total_items);
    EXPECT_EQ(consumed, total_items);
    EXPECT_TRUE(queue.empty());
}

TEST(UnboundedQueueMPMCTest, HighContentionStressTest)
{
    UnboundedQueue<int> queue;
    constexpr int ops_per_thread = 1000;
    constexpr int num_threads = 8;

    std::atomic<int> total_produced{0};
    std::atomic<int> total_consumed{0};

    // 4 producers + 4 consumers all fighting for access
    std::vector<std::thread> threads;
    threads.reserve(num_threads);

    // Producers
    for (int i = 0; i < num_threads / 2; ++i) {
        threads.emplace_back([&] {
            for (int j = 0; j < ops_per_thread; ++j) {
                queue.push(j);
                total_produced++;
            }
        });
    }

    // Consumers
    for (int i = 0; i < num_threads / 2; ++i) {
        threads.emplace_back([&] {
            int consumed_local = 0;
            while (consumed_local < ops_per_thread) {
                auto result = queue.tryPop();
                if (result.isOk()) {
                    consumed_local++;
                    total_consumed++;
                } else {
                    std::this_thread::yield();
                }
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    EXPECT_EQ(total_produced, ops_per_thread * (num_threads / 2));
    EXPECT_EQ(total_consumed, ops_per_thread * (num_threads / 2));
}

TEST(UnboundedQueueMPMCTest, NoLostUpdates)
{
    UnboundedQueue<int> queue;
    constexpr int total_items = 10000;

    std::atomic<int> produced{0};
    std::atomic<int> consumed{0};

    // Multiple producers
    std::thread p1([&] {
        for (int i = 0; i < total_items / 2; ++i) {
            queue.push(i);
            produced++;
        }
    });

    std::thread p2([&] {
        for (int i = total_items / 2; i < total_items; ++i) {
            queue.push(i);
            produced++;
        }
    });

    // Multiple consumers
    std::thread c1([&] {
        while (consumed < total_items) {
            auto result = queue.tryPop();
            if (result.isOk()) {
                consumed++;
            }
        }
    });

    p1.join();
    p2.join();
    c1.join();

    EXPECT_EQ(produced, total_items);
    EXPECT_EQ(consumed, total_items);
    EXPECT_TRUE(queue.empty());
}

// ============================================================================
// Timeout Tests
// ============================================================================

TEST(UnboundedQueueTimeoutTest, ZeroTimeout)
{
    UnboundedQueue<int> queue;

    auto result = queue.popFor(0ms);

    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error(), StatusCode::deadline_exceeded);
}

TEST(UnboundedQueueTimeoutTest, VeryShortTimeout)
{
    UnboundedQueue<int> queue;

    auto result = queue.popFor(1ms);

    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error(), StatusCode::deadline_exceeded);
}

TEST(UnboundedQueueTimeoutTest, TimeoutAccuracy)
{
    UnboundedQueue<int> queue;

    auto start = std::chrono::steady_clock::now();
    auto result = queue.popFor(50ms);
    auto elapsed = std::chrono::steady_clock::now() - start;

    EXPECT_TRUE(result.isErr());
    EXPECT_EQ(result.error(), StatusCode::deadline_exceeded);

    // Allow ±10-30ms tolerance for OS scheduling variance
    EXPECT_GE(elapsed, 40ms);
    EXPECT_LE(elapsed, 80ms);
}

// ============================================================================
// Edge Case Tests
// ============================================================================

TEST(UnboundedQueueEdgeCaseTest, StringType)
{
    UnboundedQueue<std::string> queue;

    queue.push("hello");
    queue.push("world");

    auto result = queue.tryPop();
    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), "hello");
}

TEST(UnboundedQueueEdgeCaseTest, ComplexType)
{
    struct Data {
        int id;
        std::string name;
        std::vector<int> values;
    };

    UnboundedQueue<Data> queue;

    Data d1{1, "first", {1, 2, 3}};
    queue.push(d1);

    auto result = queue.tryPop();
    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value().id, 1);
    EXPECT_EQ(result.value().name, "first");
    EXPECT_EQ(result.value().values.size(), 3);
}

TEST(UnboundedQueueEdgeCaseTest, PushPopAlternating)
{
    UnboundedQueue<int> queue;

    // Alternating push/pop should keep size at 0-1
    for (int i = 0; i < 100; ++i) {
        queue.push(i);
        EXPECT_EQ(queue.size(), 1);

        auto result = queue.tryPop();
        EXPECT_TRUE(result.isOk());
        EXPECT_EQ(result.value(), i);
        EXPECT_EQ(queue.size(), 0);
    }
}

TEST(UnboundedQueueEdgeCaseTest, RapidPushPopCycles)
{
    UnboundedQueue<int> queue;

    // Fill and drain multiple times (tests node recycling)
    for (int cycle = 0; cycle < 10; ++cycle) {
        // Fill
        for (int i = 0; i < 100; ++i) {
            queue.push(i);
        }
        EXPECT_EQ(queue.size(), 100);

        // Drain
        for (int i = 0; i < 100; ++i) {
            auto result = queue.tryPop();
            EXPECT_TRUE(result.isOk());
        }
        EXPECT_TRUE(queue.empty());
    }
}

TEST(UnboundedQueueEdgeCaseTest, LargeCapacityGrowth)
{
    UnboundedQueue<int> queue;
    constexpr int large_count = 100000;

    // Push many elements
    for (int i = 0; i < large_count; ++i) {
        queue.push(i);
    }

    EXPECT_EQ(queue.size(), large_count);

    // Pop all
    for (int i = 0; i < large_count; ++i) {
        auto result = queue.tryPop();
        EXPECT_TRUE(result.isOk());
        EXPECT_EQ(result.value(), i);
    }

    EXPECT_TRUE(queue.empty());
}

TEST(UnboundedQueueEdgeCaseTest, MoveSemantics)
{
    UnboundedQueue<std::string> queue;

    std::string str = "moved_value";
    queue.push(std::move(str));

    // str should be moved-from (empty or unspecified state)
    // We can't assert exact state, but size should be 1
    EXPECT_EQ(queue.size(), 1);

    auto result = queue.tryPop();
    EXPECT_TRUE(result.isOk());
    EXPECT_EQ(result.value(), "moved_value");
}

TEST(UnboundedQueueEdgeCaseTest, TryPushEquivalentToPush)
{
    UnboundedQueue<int> queue;

    // For unbounded queue, tryPush should behave identically to push
    auto result1 = queue.push(10);
    auto result2 = queue.tryPush(20);

    EXPECT_TRUE(result1.isOk());
    EXPECT_TRUE(result2.isOk());
    EXPECT_EQ(queue.size(), 2);

    EXPECT_EQ(queue.tryPop().value(), 10);
    EXPECT_EQ(queue.tryPop().value(), 20);
}

}  // namespace
