#include <trlc/threadsafe/lockfree/mpsc_queue.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace trlc::threadsafe::lockfree;
using namespace trlc::threadsafe::core;

// ============================================================================
// Basic Functionality Tests
// ============================================================================

TEST(MPSCQueueBasicTest, ConstructDestruct)
{
    MPSCQueue<int> queue;
    EXPECT_TRUE(queue.empty());
}

TEST(MPSCQueueBasicTest, SinglePushPop)
{
    MPSCQueue<int> queue;

    queue.push(42);
    EXPECT_FALSE(queue.empty());

    auto value = queue.tryPop();
    ASSERT_TRUE(value.isSome());
    EXPECT_EQ(value.value(), 42);
    EXPECT_TRUE(queue.empty());
}

TEST(MPSCQueueBasicTest, PopEmptyReturnsNone)
{
    MPSCQueue<int> queue;

    auto value = queue.tryPop();
    EXPECT_TRUE(value.isNone());
}

TEST(MPSCQueueBasicTest, FIFOOrdering)
{
    MPSCQueue<int> queue;

    for (int i = 0; i < 100; ++i) {
        queue.push(i);
    }

    for (int i = 0; i < 100; ++i) {
        auto value = queue.tryPop();
        ASSERT_TRUE(value.isSome());
        EXPECT_EQ(value.value(), i);
    }

    EXPECT_TRUE(queue.empty());
}

TEST(MPSCQueueBasicTest, InterleavedPushPop)
{
    MPSCQueue<int> queue;

    queue.push(1);
    queue.push(2);

    auto v1 = queue.tryPop();
    ASSERT_TRUE(v1.isSome());
    EXPECT_EQ(v1.value(), 1);

    queue.push(3);

    auto v2 = queue.tryPop();
    ASSERT_TRUE(v2.isSome());
    EXPECT_EQ(v2.value(), 2);

    auto v3 = queue.tryPop();
    ASSERT_TRUE(v3.isSome());
    EXPECT_EQ(v3.value(), 3);

    EXPECT_TRUE(queue.empty());
}

// ============================================================================
// Move Semantics Tests
// ============================================================================

TEST(MPSCQueueMoveTest, UniquePtrMoveOnly)
{
    MPSCQueue<std::unique_ptr<int>> queue;

    auto ptr = std::make_unique<int>(42);
    queue.push(std::move(ptr));

    EXPECT_FALSE(queue.empty());

    auto value = queue.tryPop();
    ASSERT_TRUE(value.isSome());
    ASSERT_NE(value.value(), nullptr);
    EXPECT_EQ(*value.value(), 42);
}

TEST(MPSCQueueMoveTest, StringMove)
{
    MPSCQueue<std::string> queue;

    std::string s = "Hello, World!";
    queue.push(std::move(s));

    auto value = queue.tryPop();
    ASSERT_TRUE(value.isSome());
    EXPECT_EQ(value.value(), "Hello, World!");
}

TEST(MPSCQueueMoveTest, ComplexTypeMove)
{
    struct Complex {
        int id;
        std::string name;
        std::vector<int> data;

        Complex(int i, std::string n, std::vector<int> d)
            : id(i), name(std::move(n)), data(std::move(d))
        {
        }
    };

    MPSCQueue<Complex> queue;

    Complex obj{42, "test", {1, 2, 3, 4, 5}};
    queue.push(std::move(obj));

    auto value = queue.tryPop();
    ASSERT_TRUE(value.isSome());
    EXPECT_EQ(value.value().id, 42);
    EXPECT_EQ(value.value().name, "test");
    EXPECT_EQ(value.value().data.size(), 5);
}

// ============================================================================
// Bulk Operations Tests
// ============================================================================

TEST(MPSCQueueBulkTest, TryPopBulkPartial)
{
    MPSCQueue<int> queue;

    // Push 50 elements
    for (int i = 0; i < 50; ++i) {
        queue.push(i);
    }

    // Pop 30 elements
    std::vector<int> batch;
    size_t count = queue.tryPopBulk(std::back_inserter(batch), 30);

    EXPECT_EQ(count, 30);
    EXPECT_EQ(batch.size(), 30);

    // Verify FIFO ordering
    for (size_t i = 0; i < 30; ++i) {
        EXPECT_EQ(batch[i], static_cast<int>(i));
    }

    // Verify remaining elements
    EXPECT_FALSE(queue.empty());
    auto value = queue.tryPop();
    ASSERT_TRUE(value.isSome());
    EXPECT_EQ(value.value(), 30);
}

TEST(MPSCQueueBulkTest, TryPopBulkAll)
{
    MPSCQueue<int> queue;

    for (int i = 0; i < 100; ++i) {
        queue.push(i);
    }

    std::vector<int> batch;
    size_t count = queue.tryPopBulk(std::back_inserter(batch), 100);

    EXPECT_EQ(count, 100);
    EXPECT_EQ(batch.size(), 100);
    EXPECT_TRUE(queue.empty());

    // Verify FIFO ordering
    for (size_t i = 0; i < 100; ++i) {
        EXPECT_EQ(batch[i], static_cast<int>(i));
    }
}

TEST(MPSCQueueBulkTest, TryPopBulkEmpty)
{
    MPSCQueue<int> queue;

    std::vector<int> batch;
    size_t count = queue.tryPopBulk(std::back_inserter(batch), 10);

    EXPECT_EQ(count, 0);
    EXPECT_EQ(batch.size(), 0);
}

TEST(MPSCQueueBulkTest, TryPopBulkMoreThanAvailable)
{
    MPSCQueue<int> queue;

    for (int i = 0; i < 20; ++i) {
        queue.push(i);
    }

    std::vector<int> batch;
    size_t count = queue.tryPopBulk(std::back_inserter(batch), 100);

    EXPECT_EQ(count, 20);
    EXPECT_EQ(batch.size(), 20);
    EXPECT_TRUE(queue.empty());
}

// ============================================================================
// Multi-Threaded Tests
// ============================================================================

TEST(MPSCQueueMultiThreadTest, TwoProducersOneConsumer)
{
    MPSCQueue<int> queue;
    constexpr int items_per_producer = 100;

    std::thread p1([&] {
        for (int i = 0; i < items_per_producer; ++i) {
            queue.push(i);
        }
    });

    std::thread p2([&] {
        for (int i = items_per_producer; i < 2 * items_per_producer; ++i) {
            queue.push(i);
        }
    });

    std::thread consumer([&] {
        std::vector<int> received;
        received.reserve(2 * items_per_producer);

        while (received.size() < 2 * items_per_producer) {
            auto value = queue.tryPop();
            if (value) {
                received.push_back(value.value());
            }
        }

        EXPECT_EQ(received.size(), 2 * items_per_producer);
    });

    p1.join();
    p2.join();
    consumer.join();

    EXPECT_TRUE(queue.empty());
}

TEST(MPSCQueueMultiThreadTest, FourProducersOneConsumer)
{
    MPSCQueue<int> queue;
    constexpr int producers = 4;
    constexpr int items_per_producer = 250;
    constexpr int total_items = producers * items_per_producer;

    std::vector<std::thread> producer_threads;
    for (int p = 0; p < producers; ++p) {
        producer_threads.emplace_back([&, p] {
            int base = p * items_per_producer;
            for (int i = 0; i < items_per_producer; ++i) {
                queue.push(base + i);
            }
        });
    }

    std::atomic<bool> done{false};
    std::vector<int> received;
    received.reserve(total_items);

    std::thread consumer([&] {
        while (!done.load(std::memory_order_acquire) || !queue.empty()) {
            auto value = queue.tryPop();
            if (value) {
                received.push_back(value.value());
            }
        }
    });

    for (auto& t : producer_threads) {
        t.join();
    }
    done.store(true, std::memory_order_release);
    consumer.join();

    EXPECT_EQ(received.size(), total_items);
    EXPECT_TRUE(queue.empty());

    // Verify all items received (order not guaranteed across producers)
    std::sort(received.begin(), received.end());
    for (int i = 0; i < total_items; ++i) {
        EXPECT_EQ(received[i], i);
    }
}

TEST(MPSCQueueMultiThreadTest, EightProducersOneConsumer)
{
    MPSCQueue<int> queue;
    constexpr int producers = 8;
    constexpr int items_per_producer = 125;
    constexpr int total_items = producers * items_per_producer;

    std::vector<std::thread> producer_threads;
    for (int p = 0; p < producers; ++p) {
        producer_threads.emplace_back([&, p] {
            int base = p * items_per_producer;
            for (int i = 0; i < items_per_producer; ++i) {
                queue.push(base + i);
            }
        });
    }

    std::atomic<bool> done{false};
    std::vector<int> received;
    received.reserve(total_items);

    std::thread consumer([&] {
        while (!done.load(std::memory_order_acquire) || !queue.empty()) {
            auto value = queue.tryPop();
            if (value) {
                received.push_back(value.value());
            }
        }
    });

    for (auto& t : producer_threads) {
        t.join();
    }
    done.store(true, std::memory_order_release);
    consumer.join();

    EXPECT_EQ(received.size(), total_items);
    EXPECT_TRUE(queue.empty());
}

TEST(MPSCQueueMultiThreadTest, MoveOnlyTypeConcurrent)
{
    MPSCQueue<std::unique_ptr<std::string>> queue;
    constexpr int producers = 4;
    constexpr int items_per_producer = 50;
    constexpr int total_items = producers * items_per_producer;

    std::vector<std::thread> producer_threads;
    for (int p = 0; p < producers; ++p) {
        producer_threads.emplace_back([&, p] {
            for (int i = 0; i < items_per_producer; ++i) {
                auto msg = std::make_unique<std::string>("Producer " + std::to_string(p) +
                                                         " Message " + std::to_string(i));
                queue.push(std::move(msg));
            }
        });
    }

    std::atomic<bool> done{false};
    std::atomic<int> count{0};

    std::thread consumer([&] {
        while (!done.load(std::memory_order_acquire) || !queue.empty()) {
            auto value = queue.tryPop();
            if (value && value.value()) {
                count.fetch_add(1, std::memory_order_relaxed);
            }
        }
    });

    for (auto& t : producer_threads) {
        t.join();
    }
    done.store(true, std::memory_order_release);
    consumer.join();

    EXPECT_EQ(count.load(), total_items);
    EXPECT_TRUE(queue.empty());
}

// ============================================================================
// Stress Tests
// ============================================================================

TEST(MPSCQueueStressTest, HighContentionShortDuration)
{
    MPSCQueue<int> queue;
    constexpr int producers = 8;
    constexpr int duration_ms = 100;

    std::atomic<bool> running{true};
    std::atomic<int> push_count{0};
    std::atomic<int> pop_count{0};

    // Producer threads
    std::vector<std::thread> producer_threads;
    for (int p = 0; p < producers; ++p) {
        producer_threads.emplace_back([&, p] {
            int local_count = 0;
            while (running.load(std::memory_order_relaxed)) {
                queue.push(p * 1000000 + local_count);
                ++local_count;
            }
            push_count.fetch_add(local_count, std::memory_order_relaxed);
        });
    }

    // Consumer thread
    std::thread consumer([&] {
        int local_count = 0;
        while (running.load(std::memory_order_relaxed) || !queue.empty()) {
            if (queue.tryPop()) {
                ++local_count;
            }
        }
        pop_count.store(local_count, std::memory_order_relaxed);
    });

    // Run for duration
    std::this_thread::sleep_for(std::chrono::milliseconds(duration_ms));
    running.store(false, std::memory_order_relaxed);

    for (auto& t : producer_threads) {
        t.join();
    }
    consumer.join();

    EXPECT_EQ(push_count.load(), pop_count.load());
    EXPECT_GT(pop_count.load(), 0);
    EXPECT_TRUE(queue.empty());
}

TEST(MPSCQueueStressTest, BurstyTraffic)
{
    MPSCQueue<int> queue;
    constexpr int producers = 4;
    constexpr int bursts = 50;
    constexpr int items_per_burst = 100;
    constexpr int total_items = producers * bursts * items_per_burst;

    std::vector<std::thread> producer_threads;
    for (int p = 0; p < producers; ++p) {
        producer_threads.emplace_back([&, p] {
            for (int b = 0; b < bursts; ++b) {
                // Burst of pushes
                for (int i = 0; i < items_per_burst; ++i) {
                    queue.push(p * 1000000 + b * 1000 + i);
                }
                // Small delay between bursts
                std::this_thread::sleep_for(std::chrono::microseconds(10));
            }
        });
    }

    std::atomic<bool> done{false};
    std::atomic<int> count{0};

    std::thread consumer([&] {
        while (!done.load(std::memory_order_acquire) || !queue.empty()) {
            // Bulk dequeue for efficiency
            std::vector<int> batch;
            size_t popped = queue.tryPopBulk(std::back_inserter(batch), 50);
            count.fetch_add(popped, std::memory_order_relaxed);
        }
    });

    for (auto& t : producer_threads) {
        t.join();
    }
    done.store(true, std::memory_order_release);
    consumer.join();

    EXPECT_EQ(count.load(), total_items);
    EXPECT_TRUE(queue.empty());
}

// ============================================================================
// Performance Tests
// ============================================================================

TEST(MPSCQueuePerformanceTest, SingleProducerLatency)
{
    MPSCQueue<int> queue;
    constexpr int iterations = 10000;

    auto start = std::chrono::steady_clock::now();

    for (int i = 0; i < iterations; ++i) {
        queue.push(i);
        (void)queue.tryPop();
    }

    auto end = std::chrono::steady_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start);

    double avg_ns = static_cast<double>(duration.count()) / (2 * iterations);

    // Print performance (informational)
    std::cout << "Average operation time: " << avg_ns << "ns\n";

    // Very relaxed threshold for debug builds
    EXPECT_LT(avg_ns, 10000.0);  // Less than 10μs per operation
}

TEST(MPSCQueuePerformanceTest, MultiProducerThroughput)
{
    MPSCQueue<int> queue;
    constexpr int producers = 4;
    constexpr int items_per_producer = 10000;
    constexpr int total_items = producers * items_per_producer;

    auto start = std::chrono::steady_clock::now();

    std::vector<std::thread> producer_threads;
    for (int p = 0; p < producers; ++p) {
        producer_threads.emplace_back([&, p] {
            int base = p * items_per_producer;
            for (int i = 0; i < items_per_producer; ++i) {
                queue.push(base + i);
            }
        });
    }

    std::thread consumer([&] {
        int count = 0;
        while (count < total_items) {
            if (queue.tryPop()) {
                ++count;
            }
        }
    });

    for (auto& t : producer_threads) {
        t.join();
    }
    consumer.join();

    auto end = std::chrono::steady_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);

    double ops_per_sec = (total_items * 1000.0) / duration.count();

    std::cout << "Throughput: " << (ops_per_sec / 1000000.0) << "M ops/sec\n";
    std::cout << "Duration: " << duration.count() << "ms\n";

    EXPECT_TRUE(queue.empty());
}

// ============================================================================
// Memory Safety Tests (ASan/TSan)
// ============================================================================

TEST(MPSCQueueMemoryTest, NoMemoryLeaks)
{
    // ASan will detect leaks automatically
    constexpr int iterations = 1000;

    for (int i = 0; i < iterations; ++i) {
        MPSCQueue<std::unique_ptr<int>> queue;

        for (int j = 0; j < 10; ++j) {
            queue.push(std::make_unique<int>(j));
        }

        while (queue.tryPop()) {
            // Destructor cleans up
        }
    }
}

TEST(MPSCQueueMemoryTest, NoDataRaces)
{
    // TSan will detect data races automatically
    MPSCQueue<int> queue;
    constexpr int producers = 4;
    constexpr int items = 1000;

    std::vector<std::thread> producer_threads;
    for (int p = 0; p < producers; ++p) {
        producer_threads.emplace_back([&, p] {
            for (int i = 0; i < items; ++i) {
                queue.push(p * items + i);
            }
        });
    }

    std::atomic<bool> done{false};
    std::thread consumer([&] {
        int count = 0;
        while (!done.load(std::memory_order_acquire) || !queue.empty()) {
            if (queue.tryPop()) {
                ++count;
            }
        }
        EXPECT_EQ(count, producers * items);
    });

    for (auto& t : producer_threads) {
        t.join();
    }
    done.store(true, std::memory_order_release);
    consumer.join();
}
