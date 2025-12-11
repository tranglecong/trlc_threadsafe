#include <trlc/threadsafe/lockfree/spsc_queue.hpp>

#include <gtest/gtest.h>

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

TEST(SPSCQueueBasicTest, DefaultConstruction)
{
    SPSCQueue<int, 8> queue;

    EXPECT_EQ(queue.size(), 0);
    EXPECT_TRUE(queue.empty());
    EXPECT_FALSE(queue.full());
    EXPECT_EQ(queue.capacity(), 8);
}

TEST(SPSCQueueBasicTest, PushSingleElement)
{
    SPSCQueue<int, 8> queue;

    EXPECT_TRUE(queue.tryPush(42));
    EXPECT_EQ(queue.size(), 1);
    EXPECT_FALSE(queue.empty());
    EXPECT_FALSE(queue.full());
}

TEST(SPSCQueueBasicTest, PopSingleElement)
{
    SPSCQueue<int, 8> queue;
    queue.tryPush(42);

    int value;
    EXPECT_TRUE(queue.tryPop(value));
    EXPECT_EQ(value, 42);
    EXPECT_EQ(queue.size(), 0);
    EXPECT_TRUE(queue.empty());
}

TEST(SPSCQueueBasicTest, PopWithOption)
{
    SPSCQueue<int, 8> queue;
    queue.tryPush(42);

    auto result = queue.tryPop();
    EXPECT_TRUE(result.isSome());
    EXPECT_EQ(result.value(), 42);
    EXPECT_TRUE(queue.empty());
}

TEST(SPSCQueueBasicTest, PopEmptyQueue)
{
    SPSCQueue<int, 8> queue;

    int value;
    EXPECT_FALSE(queue.tryPop(value));

    auto result = queue.tryPop();
    EXPECT_TRUE(result.isNone());
}

TEST(SPSCQueueBasicTest, PushUntilFull)
{
    SPSCQueue<int, 8> queue;

    // Can push N-1 elements (one slot reserved for full/empty distinction)
    for (int i = 0; i < 7; ++i) {
        EXPECT_TRUE(queue.tryPush(i)) << "Failed to push element " << i;
    }

    EXPECT_TRUE(queue.full());
    EXPECT_FALSE(queue.tryPush(999));  // Should fail, queue is full
}

TEST(SPSCQueueBasicTest, FIFOOrdering)
{
    SPSCQueue<int, 16> queue;

    // Push elements
    for (int i = 0; i < 10; ++i) {
        EXPECT_TRUE(queue.tryPush(i));
    }

    // Pop and verify FIFO order
    for (int i = 0; i < 10; ++i) {
        auto result = queue.tryPop();
        ASSERT_TRUE(result.isSome());
        EXPECT_EQ(result.value(), i) << "Wrong order at index " << i;
    }

    EXPECT_TRUE(queue.empty());
}

// ============================================================================
// Move Semantics Tests
// ============================================================================

TEST(SPSCQueueMoveTest, MoveOnlyType)
{
    SPSCQueue<std::unique_ptr<int>, 8> queue;

    auto ptr = std::make_unique<int>(42);
    EXPECT_TRUE(queue.tryPush(std::move(ptr)));
    EXPECT_EQ(ptr, nullptr);  // Moved from

    auto result = queue.tryPop();
    ASSERT_TRUE(result.isSome());
    EXPECT_EQ(*result.value(), 42);
}

TEST(SPSCQueueMoveTest, StringType)
{
    SPSCQueue<std::string, 8> queue;

    std::string str = "Hello, World!";
    EXPECT_TRUE(queue.tryPush(std::move(str)));

    auto result = queue.tryPop();
    ASSERT_TRUE(result.isSome());
    EXPECT_EQ(result.value(), "Hello, World!");
}

TEST(SPSCQueueMoveTest, ComplexType)
{
    struct ComplexType {
        int a;
        std::string b;
        std::vector<int> c;

        bool operator==(const ComplexType& other) const
        {
            return a == other.a && b == other.b && c == other.c;
        }
    };

    SPSCQueue<ComplexType, 8> queue;

    ComplexType value{42, "test", {1, 2, 3}};
    EXPECT_TRUE(queue.tryPush(std::move(value)));

    auto result = queue.tryPop();
    ASSERT_TRUE(result.isSome());
    EXPECT_EQ(result.value().a, 42);
    EXPECT_EQ(result.value().b, "test");
    EXPECT_EQ(result.value().c, std::vector<int>({1, 2, 3}));
}

// ============================================================================
// Wrap-Around Tests
// ============================================================================

TEST(SPSCQueueWrapTest, WrapAroundBasic)
{
    SPSCQueue<int, 8> queue;

    // Fill and drain multiple times to test wrap-around
    for (int cycle = 0; cycle < 5; ++cycle) {
        for (int i = 0; i < 7; ++i) {
            EXPECT_TRUE(queue.tryPush(cycle * 100 + i));
        }

        for (int i = 0; i < 7; ++i) {
            auto result = queue.tryPop();
            ASSERT_TRUE(result.isSome());
            EXPECT_EQ(result.value(), cycle * 100 + i);
        }

        EXPECT_TRUE(queue.empty());
    }
}

TEST(SPSCQueueWrapTest, AlternatingPushPop)
{
    SPSCQueue<int, 8> queue;

    // Alternate push and pop to exercise wrap-around
    for (int i = 0; i < 100; ++i) {
        EXPECT_TRUE(queue.tryPush(i));
        auto result = queue.tryPop();
        ASSERT_TRUE(result.isSome());
        EXPECT_EQ(result.value(), i);
    }

    EXPECT_TRUE(queue.empty());
}

TEST(SPSCQueueWrapTest, PartialWrapAround)
{
    SPSCQueue<int, 8> queue;

    // Push 5, pop 3, push 5, pop 7 -> exercises wrap-around
    for (int i = 0; i < 5; ++i) {
        EXPECT_TRUE(queue.tryPush(i));
    }

    for (int i = 0; i < 3; ++i) {
        auto result = queue.tryPop();
        ASSERT_TRUE(result.isSome());
        EXPECT_EQ(result.value(), i);
    }

    for (int i = 5; i < 10; ++i) {
        EXPECT_TRUE(queue.tryPush(i));
    }

    for (int i = 3; i < 10; ++i) {
        auto result = queue.tryPop();
        ASSERT_TRUE(result.isSome());
        EXPECT_EQ(result.value(), i);
    }

    EXPECT_TRUE(queue.empty());
}

// ============================================================================
// Size Query Tests
// ============================================================================

TEST(SPSCQueueSizeTest, SizeTracking)
{
    SPSCQueue<int, 16> queue;

    EXPECT_EQ(queue.size(), 0);

    for (int i = 0; i < 10; ++i) {
        queue.tryPush(i);
        EXPECT_EQ(queue.size(), i + 1);
    }

    for (int i = 0; i < 10; ++i) {
        queue.tryPop();
        EXPECT_EQ(queue.size(), 9 - i);
    }
}

TEST(SPSCQueueSizeTest, MaxSize)
{
    SPSCQueue<int, 8> queue;

    // Fill to capacity (N-1 elements)
    for (int i = 0; i < 7; ++i) {
        queue.tryPush(i);
    }

    EXPECT_EQ(queue.size(), 7);
    EXPECT_TRUE(queue.full());
}

// ============================================================================
// Multi-Threaded Correctness Tests
// ============================================================================

TEST(SPSCQueueMultiThreadTest, ProducerConsumer)
{
    SPSCQueue<int, 1024> queue;
    constexpr int num_elements = 10000;
    std::atomic<bool> producer_done{false};

    // Producer thread
    std::thread producer([&] {
        for (int i = 0; i < num_elements; ++i) {
            while (!queue.tryPush(i)) {
                // Spin if full
            }
        }
        producer_done.store(true, std::memory_order_release);
    });

    // Consumer thread
    std::thread consumer([&] {
        int expected = 0;
        while (expected < num_elements) {
            if (auto value = queue.tryPop()) {
                EXPECT_EQ(value.value(), expected);
                ++expected;
            }
        }
    });

    producer.join();
    consumer.join();

    EXPECT_TRUE(queue.empty());
}

TEST(SPSCQueueMultiThreadTest, HighThroughput)
{
    SPSCQueue<int, 1024> queue;
    constexpr int num_elements = 100000;

    std::thread producer([&] {
        for (int i = 0; i < num_elements; ++i) {
            while (!queue.tryPush(i)) {
                std::this_thread::yield();
            }
        }
    });

    std::thread consumer([&] {
        int count = 0;
        while (count < num_elements) {
            if (auto value = queue.tryPop()) {
                ++count;
            } else {
                std::this_thread::yield();
            }
        }
    });

    producer.join();
    consumer.join();

    EXPECT_TRUE(queue.empty());
}

TEST(SPSCQueueMultiThreadTest, MoveOnlyConcurrent)
{
    SPSCQueue<std::unique_ptr<int>, 256> queue;
    constexpr int num_elements = 5000;

    std::thread producer([&] {
        for (int i = 0; i < num_elements; ++i) {
            auto ptr = std::make_unique<int>(i);
            while (!queue.tryPush(std::move(ptr))) {
                // Spin if full
            }
        }
    });

    std::thread consumer([&] {
        int expected = 0;
        while (expected < num_elements) {
            if (auto value = queue.tryPop()) {
                EXPECT_EQ(*value.value(), expected);
                ++expected;
            }
        }
    });

    producer.join();
    consumer.join();
}

// ============================================================================
// Stress Tests
// ============================================================================

TEST(SPSCQueueStressTest, ContinuousOperation)
{
    SPSCQueue<int, 512> queue;
    constexpr auto duration = std::chrono::milliseconds(100);
    std::atomic<bool> stop{false};
    std::atomic<size_t> push_count{0};
    std::atomic<size_t> pop_count{0};

    std::thread producer([&] {
        int value = 0;
        auto start = std::chrono::steady_clock::now();
        while (std::chrono::steady_clock::now() - start < duration) {
            if (queue.tryPush(value)) {
                ++value;
                push_count.fetch_add(1, std::memory_order_relaxed);
            }
        }
        stop.store(true, std::memory_order_release);
    });

    std::thread consumer([&] {
        while (!stop.load(std::memory_order_acquire) || !queue.empty()) {
            if (auto value = queue.tryPop()) {
                pop_count.fetch_add(1, std::memory_order_relaxed);
            }
        }
    });

    producer.join();
    consumer.join();

    // All pushed elements should be popped
    EXPECT_EQ(push_count.load(), pop_count.load());
    EXPECT_TRUE(queue.empty());

    // Should process many elements
    EXPECT_GT(pop_count.load(), 10000u);
}

TEST(SPSCQueueStressTest, BurstyTraffic)
{
    SPSCQueue<int, 256> queue;
    constexpr int num_bursts = 100;
    constexpr int burst_size = 200;

    std::thread producer([&] {
        for (int burst = 0; burst < num_bursts; ++burst) {
            // Push burst
            for (int i = 0; i < burst_size; ++i) {
                while (!queue.tryPush(burst * burst_size + i)) {
                    // Spin
                }
            }
            // Small delay between bursts
            std::this_thread::sleep_for(std::chrono::microseconds(10));
        }
    });

    std::thread consumer([&] {
        int expected = 0;
        int total = num_bursts * burst_size;
        while (expected < total) {
            if (auto value = queue.tryPop()) {
                EXPECT_EQ(value.value(), expected);
                ++expected;
            }
        }
    });

    producer.join();
    consumer.join();
}

// ============================================================================
// Boundary Condition Tests
// ============================================================================

TEST(SPSCQueueBoundaryTest, SmallCapacity)
{
    SPSCQueue<int, 2> queue;  // Capacity 2, usable 1

    EXPECT_TRUE(queue.tryPush(1));
    EXPECT_TRUE(queue.full());
    EXPECT_FALSE(queue.tryPush(2));

    auto result = queue.tryPop();
    ASSERT_TRUE(result.isSome());
    EXPECT_EQ(result.value(), 1);

    EXPECT_TRUE(queue.empty());
}

TEST(SPSCQueueBoundaryTest, LargeCapacity)
{
    SPSCQueue<int, 4096> queue;

    // Fill to near capacity
    for (int i = 0; i < 4095; ++i) {
        EXPECT_TRUE(queue.tryPush(i));
    }

    EXPECT_TRUE(queue.full());
    EXPECT_FALSE(queue.tryPush(9999));

    // Drain
    for (int i = 0; i < 4095; ++i) {
        auto result = queue.tryPop();
        ASSERT_TRUE(result.isSome());
        EXPECT_EQ(result.value(), i);
    }

    EXPECT_TRUE(queue.empty());
}

// ============================================================================
// Performance Characteristics Tests
// ============================================================================

TEST(SPSCQueuePerformanceTest, WaitFreeGuarantee)
{
    // This test verifies that operations complete in bounded time
    // Note: In debug builds, exact nanosecond timing is unreliable
    // This test primarily verifies that operations don't have unbounded loops

    SPSCQueue<int, 1024> queue;
    constexpr int num_ops = 10000;

    // Warmup to stabilize timing
    for (int i = 0; i < 1000; ++i) {
        queue.tryPush(i);
        queue.tryPop();
    }

    // Measure total time for all operations
    auto start = std::chrono::high_resolution_clock::now();

    for (int i = 0; i < num_ops; ++i) {
        queue.tryPush(i);
    }

    for (int i = 0; i < num_ops; ++i) {
        queue.tryPop();
    }

    auto end = std::chrono::high_resolution_clock::now();
    auto total_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();

    // Average time per operation should be reasonable (< 10 microseconds in debug mode)
    // In release mode with optimizations, this should be < 50ns per operation
    auto avg_ns_per_op = total_ns / (2 * num_ops);

#ifdef NDEBUG
    // Release mode: strict timing requirements
    EXPECT_LT(avg_ns_per_op, 100) << "Average operation time too high in release mode";
#else
    // Debug mode: relaxed timing requirements
    EXPECT_LT(avg_ns_per_op, 10000) << "Average operation time too high (possible unbounded loop?)";
#endif

    // Log performance for informational purposes
    std::cout << "Average operation time: " << avg_ns_per_op << " ns" << std::endl;
}

// ============================================================================
// Type Requirement Tests (Compile-Time)
// ============================================================================

TEST(SPSCQueueTypeTest, PowerOfTwoRequirement)
{
    // These should compile
    [[maybe_unused]] SPSCQueue<int, 1> q1;
    [[maybe_unused]] SPSCQueue<int, 2> q2;
    [[maybe_unused]] SPSCQueue<int, 4> q4;
    [[maybe_unused]] SPSCQueue<int, 8> q8;
    [[maybe_unused]] SPSCQueue<int, 16> q16;
    [[maybe_unused]] SPSCQueue<int, 1024> q1024;

    // Non-power-of-2 should fail to compile (tested manually)
    // SPSCQueue<int, 3> q3;   // ❌ Compile error
    // SPSCQueue<int, 10> q10; // ❌ Compile error

    SUCCEED();
}
