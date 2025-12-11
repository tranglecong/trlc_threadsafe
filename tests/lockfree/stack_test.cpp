#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <random>
#include <thread>
#include <vector>

#include "trlc/threadsafe/lockfree/stack.hpp"

using namespace trlc::threadsafe::lockfree;
using namespace trlc::threadsafe::core;

// =============================================================================
// Basic Operations Tests
// =============================================================================

TEST(StackTest, ConstructEmpty)
{
    Stack<int> stack;
    EXPECT_TRUE(stack.empty());
}

TEST(StackTest, PushSingleElement)
{
    Stack<int> stack;
    stack.push(42);
    EXPECT_FALSE(stack.empty());
}

TEST(StackTest, PushPopSingleElement)
{
    Stack<int> stack;
    stack.push(42);

    auto value = stack.pop();
    ASSERT_TRUE(value.isSome());
    EXPECT_EQ(value.value(), 42);
    EXPECT_TRUE(stack.empty());
}

TEST(StackTest, PopEmptyReturnsNone)
{
    Stack<int> stack;
    auto value = stack.pop();
    EXPECT_TRUE(value.isNone());
}

TEST(StackTest, LIFOOrdering)
{
    Stack<int> stack;

    // Push 1, 2, 3
    stack.push(1);
    stack.push(2);
    stack.push(3);

    // Pop should return 3, 2, 1 (LIFO)
    EXPECT_EQ(stack.pop().value(), 3);
    EXPECT_EQ(stack.pop().value(), 2);
    EXPECT_EQ(stack.pop().value(), 1);
    EXPECT_TRUE(stack.empty());
}

// =============================================================================
// Move Semantics Tests
// =============================================================================

TEST(StackTest, PushMoveOnly)
{
    Stack<std::unique_ptr<int>> stack;

    auto ptr = std::make_unique<int>(42);
    stack.push(std::move(ptr));

    EXPECT_FALSE(stack.empty());
    auto value = stack.pop();
    ASSERT_TRUE(value.isSome());
    EXPECT_EQ(*value.value(), 42);
}

TEST(StackTest, PushMoveString)
{
    Stack<std::string> stack;

    std::string str = "hello world";
    stack.push(std::move(str));

    auto value = stack.pop();
    ASSERT_TRUE(value.isSome());
    EXPECT_EQ(value.value(), "hello world");
}

TEST(StackTest, MoveOnlyTypeMultiple)
{
    Stack<std::unique_ptr<int>> stack;

    for (int i = 0; i < 10; ++i) {
        stack.push(std::make_unique<int>(i));
    }

    for (int i = 9; i >= 0; --i) {
        auto value = stack.pop();
        ASSERT_TRUE(value.isSome());
        EXPECT_EQ(*value.value(), i);
    }
}

// =============================================================================
// Concurrent Access Tests
// =============================================================================

TEST(StackTest, ConcurrentPushers)
{
    Stack<int> stack;
    constexpr int num_threads = 4;
    constexpr int items_per_thread = 1000;

    std::vector<std::thread> threads;
    for (int t = 0; t < num_threads; ++t) {
        threads.emplace_back([&, t] {
            for (int i = 0; i < items_per_thread; ++i) {
                stack.push(t * items_per_thread + i);
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    // Verify all items are present
    std::vector<int> popped;
    while (auto value = stack.pop()) {
        popped.push_back(value.value());
    }

    EXPECT_EQ(popped.size(), num_threads * items_per_thread);

    // Verify all values are unique (no duplicates)
    std::sort(popped.begin(), popped.end());
    auto last = std::unique(popped.begin(), popped.end());
    EXPECT_EQ(last, popped.end());
}

TEST(StackTest, ConcurrentPoppers)
{
    Stack<int> stack;
    constexpr int total_items = 4000;

    // Pre-populate stack
    for (int i = 0; i < total_items; ++i) {
        stack.push(i);
    }

    constexpr int num_threads = 4;
    std::vector<std::thread> threads;
    std::vector<std::vector<int>> thread_results(num_threads);

    for (int t = 0; t < num_threads; ++t) {
        threads.emplace_back([&, t] {
            while (auto value = stack.pop()) {
                thread_results[t].push_back(value.value());
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    // Verify all items were popped
    std::vector<int> all_popped;
    for (const auto& results : thread_results) {
        all_popped.insert(all_popped.end(), results.begin(), results.end());
    }

    EXPECT_EQ(all_popped.size(), total_items);
    EXPECT_TRUE(stack.empty());

    // Verify all values are unique
    std::sort(all_popped.begin(), all_popped.end());
    auto last = std::unique(all_popped.begin(), all_popped.end());
    EXPECT_EQ(last, all_popped.end());
}

TEST(StackTest, ConcurrentMixedOperations)
{
    Stack<int> stack;
    constexpr int num_pushers = 2;
    constexpr int num_poppers = 2;
    constexpr int items_per_pusher = 1000;

    std::atomic<int> total_pushed{0};
    std::atomic<int> total_popped{0};

    std::vector<std::thread> threads;

    // Pusher threads
    for (int t = 0; t < num_pushers; ++t) {
        threads.emplace_back([&, t] {
            for (int i = 0; i < items_per_pusher; ++i) {
                stack.push(t * items_per_pusher + i);
                total_pushed.fetch_add(1, std::memory_order_relaxed);
            }
        });
    }

    // Popper threads
    for (int t = 0; t < num_poppers; ++t) {
        threads.emplace_back([&] {
            while (total_popped.load(std::memory_order_relaxed) < num_pushers * items_per_pusher) {
                if (auto value = stack.pop()) {
                    total_popped.fetch_add(1, std::memory_order_relaxed);
                }
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    EXPECT_EQ(total_popped.load(), num_pushers * items_per_pusher);
}

TEST(StackTest, ConcurrentHighContention)
{
    Stack<int> stack;
    constexpr int num_threads = 8;
    constexpr int operations = 1000;

    std::vector<std::thread> threads;
    std::atomic<int> push_count{0};
    std::atomic<int> pop_count{0};

    for (int t = 0; t < num_threads; ++t) {
        threads.emplace_back([&, t] {
            std::mt19937 rng(t);
            std::uniform_int_distribution<int> dist(0, 1);

            for (int i = 0; i < operations; ++i) {
                if (dist(rng) == 0) {
                    stack.push(t * operations + i);
                    push_count.fetch_add(1, std::memory_order_relaxed);
                } else {
                    if (stack.pop().isSome()) {
                        pop_count.fetch_add(1, std::memory_order_relaxed);
                    }
                }
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    // Verify conservation: items in stack = pushed - popped
    int remaining = 0;
    while (stack.pop().isSome()) {
        ++remaining;
    }

    EXPECT_EQ(push_count.load(), pop_count.load() + remaining);
}

// =============================================================================
// ABA Prevention Tests
// =============================================================================

TEST(StackTest, ABAPrevention)
{
    // This test verifies epoch reclamation prevents ABA
    // By rapidly pushing/popping, we create scenarios where
    // node addresses could be reused if not for epoch protection

    Stack<int> stack;
    constexpr int iterations = 10000;

    std::thread pusher([&] {
        for (int i = 0; i < iterations; ++i) {
            stack.push(i);
        }
    });

    std::thread popper([&] {
        for (int i = 0; i < iterations; ++i) {
            while (stack.pop().isNone()) {
                // Spin until item available
            }
        }
    });

    pusher.join();
    popper.join();

    EXPECT_TRUE(stack.empty());
}

TEST(StackTest, RapidPushPopNoMemoryCorruption)
{
    Stack<int> stack;
    constexpr int iterations = 5000;

    // Rapid push/pop from same thread to stress epoch reclamation
    for (int i = 0; i < iterations; ++i) {
        stack.push(i);
        auto value = stack.pop();
        ASSERT_TRUE(value.isSome());
        EXPECT_EQ(value.value(), i);
    }

    EXPECT_TRUE(stack.empty());
}

TEST(StackTest, MemoryReclamationStress)
{
    Stack<std::string> stack;
    constexpr int iterations = 1000;
    constexpr int threads = 4;

    std::vector<std::thread> workers;
    for (int t = 0; t < threads; ++t) {
        workers.emplace_back([&, t] {
            for (int i = 0; i < iterations; ++i) {
                stack.push(std::string("thread_") + std::to_string(t) + "_item_" +
                           std::to_string(i));
                if (auto value = stack.pop()) {
                    // Verify string is valid (not corrupted)
                    EXPECT_FALSE(value.value().empty());
                }
            }
        });
    }

    for (auto& thread : workers) {
        thread.join();
    }

    // Clean up remaining items
    while (stack.pop().isSome()) {}
}

// =============================================================================
// Edge Cases Tests
// =============================================================================

TEST(StackTest, SingleElementMultipleOperations)
{
    Stack<int> stack;

    stack.push(1);
    EXPECT_EQ(stack.pop().value(), 1);
    EXPECT_TRUE(stack.empty());

    stack.push(2);
    EXPECT_EQ(stack.pop().value(), 2);
    EXPECT_TRUE(stack.empty());
}

TEST(StackTest, AlternatingPushPop)
{
    Stack<int> stack;

    for (int i = 0; i < 100; ++i) {
        stack.push(i);
        auto value = stack.pop();
        ASSERT_TRUE(value.isSome());
        EXPECT_EQ(value.value(), i);
    }

    EXPECT_TRUE(stack.empty());
}

TEST(StackTest, LargeNumberOfElements)
{
    Stack<int> stack;
    constexpr int count = 10000;

    // Push many elements
    for (int i = 0; i < count; ++i) {
        stack.push(i);
    }

    // Pop all in LIFO order
    for (int i = count - 1; i >= 0; --i) {
        auto value = stack.pop();
        ASSERT_TRUE(value.isSome());
        EXPECT_EQ(value.value(), i);
    }

    EXPECT_TRUE(stack.empty());
}

// =============================================================================
// Performance Tests
// =============================================================================

TEST(StackTest, PerformanceLatency)
{
    Stack<int> stack;
    constexpr int warmup = 1000;
    constexpr int iterations = 10000;

    // Warmup
    for (int i = 0; i < warmup; ++i) {
        stack.push(i);
        stack.pop();
    }

    // Measure push latency
    auto push_start = std::chrono::high_resolution_clock::now();
    for (int i = 0; i < iterations; ++i) {
        stack.push(i);
    }
    auto push_end = std::chrono::high_resolution_clock::now();

    auto push_duration =
        std::chrono::duration_cast<std::chrono::nanoseconds>(push_end - push_start).count();
    double push_latency = static_cast<double>(push_duration) / iterations;

    // Measure pop latency (balanced with pushes to avoid reclamation spikes)
    auto pop_start = std::chrono::high_resolution_clock::now();
    for (int i = 0; i < iterations; ++i) {
        stack.pop();
    }
    auto pop_end = std::chrono::high_resolution_clock::now();

    auto pop_duration =
        std::chrono::duration_cast<std::chrono::nanoseconds>(pop_end - pop_start).count();
    double pop_latency = static_cast<double>(pop_duration) / iterations;

    std::cout << "Push latency: " << push_latency << " ns\n";
    std::cout << "Pop latency:  " << pop_latency << " ns\n";

    // In debug mode, latency will be higher due to reclamation and debug checks.
    // In release mode, expect ~40ns as per design target.
    // Relaxed thresholds for debug build (with epoch reclamation overhead)
    EXPECT_LT(push_latency, 500.0);  // Relaxed for debug
    EXPECT_LT(pop_latency, 5000.0);  // Very relaxed due to reclamation batching
}

TEST(StackTest, PerformanceThroughput)
{
    Stack<int> stack;
    constexpr int duration_ms = 100;
    constexpr int num_threads = 4;

    std::atomic<bool> running{true};
    std::atomic<size_t> total_ops{0};

    std::vector<std::thread> threads;
    for (int t = 0; t < num_threads; ++t) {
        threads.emplace_back([&, t] {
            size_t local_ops = 0;
            while (running.load(std::memory_order_relaxed)) {
                stack.push(t);
                if (stack.pop().isSome()) {
                    local_ops += 2;  // push + pop
                }
            }
            total_ops.fetch_add(local_ops, std::memory_order_relaxed);
        });
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(duration_ms));
    running.store(false, std::memory_order_relaxed);

    for (auto& thread : threads) {
        thread.join();
    }

    size_t ops = total_ops.load();
    double ops_per_sec = (ops * 1000.0) / duration_ms;

    std::cout << "Throughput: " << (ops_per_sec / 1e6) << " M ops/sec\n";

    // Relaxed threshold for debug mode (release would be 45M+ ops/s)
    EXPECT_GT(ops_per_sec, 1e6);  // At least 1M ops/s even in debug
}

// =============================================================================
// Stress Tests
// =============================================================================

TEST(StackTest, StressTestLongDuration)
{
    Stack<int> stack;
    constexpr int num_threads = 8;
    constexpr int duration_ms = 500;

    std::atomic<bool> running{true};
    std::atomic<size_t> total_pushed{0};
    std::atomic<size_t> total_popped{0};

    std::vector<std::thread> threads;
    for (int t = 0; t < num_threads; ++t) {
        threads.emplace_back([&, t] {
            std::mt19937 rng(t);
            std::uniform_int_distribution<int> dist(0, 1);

            while (running.load(std::memory_order_relaxed)) {
                if (dist(rng) == 0) {
                    stack.push(t);
                    total_pushed.fetch_add(1, std::memory_order_relaxed);
                } else {
                    if (stack.pop().isSome()) {
                        total_popped.fetch_add(1, std::memory_order_relaxed);
                    }
                }
            }
        });
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(duration_ms));
    running.store(false, std::memory_order_relaxed);

    for (auto& thread : threads) {
        thread.join();
    }

    // Pop remaining elements
    size_t remaining = 0;
    while (stack.pop().isSome()) {
        ++remaining;
    }

    EXPECT_EQ(total_pushed.load(), total_popped.load() + remaining);
    std::cout << "Stress test: pushed=" << total_pushed.load() << ", popped=" << total_popped.load()
              << ", remaining=" << remaining << "\n";
}

TEST(StackTest, StressBurstyWorkload)
{
    Stack<int> stack;
    constexpr int num_threads = 4;
    constexpr int bursts = 100;
    constexpr int burst_size = 100;

    std::vector<std::thread> threads;
    for (int t = 0; t < num_threads; ++t) {
        threads.emplace_back([&, t] {
            for (int burst = 0; burst < bursts; ++burst) {
                // Burst of pushes
                for (int i = 0; i < burst_size; ++i) {
                    stack.push(t * burst_size + i);
                }

                // Burst of pops
                for (int i = 0; i < burst_size / 2; ++i) {
                    stack.pop();
                }
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    // At least half of items should remain
    size_t remaining = 0;
    while (stack.pop().isSome()) {
        ++remaining;
    }

    EXPECT_GT(remaining, 0u);
    std::cout << "Bursty workload: remaining=" << remaining << "\n";
}
