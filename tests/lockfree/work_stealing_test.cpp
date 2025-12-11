#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>
#include <vector>

#include "trlc/threadsafe/lockfree/work_stealing.hpp"

using namespace trlc::threadsafe;
using namespace trlc::threadsafe::lockfree;

namespace
{

// ============================================================================
// Basic Functionality Tests
// ============================================================================

TEST(WorkStealingTest, DefaultConstruction)
{
    WorkStealing<int> deque;
    EXPECT_TRUE(deque.empty());
    EXPECT_EQ(deque.size(), 0u);
}

TEST(WorkStealingTest, PushAndPop)
{
    WorkStealing<int> deque;

    deque.push(1);
    EXPECT_FALSE(deque.empty());
    EXPECT_EQ(deque.size(), 1u);

    auto value = deque.pop();
    ASSERT_TRUE(value.isSome());
    EXPECT_EQ(value.value(), 1);
    EXPECT_TRUE(deque.empty());
}

TEST(WorkStealingTest, PushAndSteal)
{
    WorkStealing<int> deque;

    deque.push(1);
    EXPECT_FALSE(deque.empty());

    auto value = deque.steal();
    ASSERT_TRUE(value.isSome());
    EXPECT_EQ(value.value(), 1);
    EXPECT_TRUE(deque.empty());
}

TEST(WorkStealingTest, EmptyPopReturnsNone)
{
    WorkStealing<int> deque;

    auto value = deque.pop();
    EXPECT_FALSE(value.isSome());
}

TEST(WorkStealingTest, EmptyStealReturnsNone)
{
    WorkStealing<int> deque;

    auto value = deque.steal();
    EXPECT_FALSE(value.isSome());
}

// ============================================================================
// LIFO/FIFO Ordering Tests
// ============================================================================

TEST(WorkStealingTest, PopOrderingIsLIFO)
{
    WorkStealing<int> deque;

    // Push 1, 2, 3
    deque.push(1);
    deque.push(2);
    deque.push(3);

    // Pop should return LIFO: 3, 2, 1
    auto v1 = deque.pop();
    ASSERT_TRUE(v1.isSome());
    EXPECT_EQ(v1.value(), 3);

    auto v2 = deque.pop();
    ASSERT_TRUE(v2.isSome());
    EXPECT_EQ(v2.value(), 2);

    auto v3 = deque.pop();
    ASSERT_TRUE(v3.isSome());
    EXPECT_EQ(v3.value(), 1);

    EXPECT_TRUE(deque.empty());
}

TEST(WorkStealingTest, StealOrderingIsFIFO)
{
    WorkStealing<int> deque;

    // Push 1, 2, 3
    deque.push(1);
    deque.push(2);
    deque.push(3);

    // Steal should return FIFO: 1, 2, 3
    auto v1 = deque.steal();
    ASSERT_TRUE(v1.isSome());
    EXPECT_EQ(v1.value(), 1);

    auto v2 = deque.steal();
    ASSERT_TRUE(v2.isSome());
    EXPECT_EQ(v2.value(), 2);

    auto v3 = deque.steal();
    ASSERT_TRUE(v3.isSome());
    EXPECT_EQ(v3.value(), 3);

    EXPECT_TRUE(deque.empty());
}

TEST(WorkStealingTest, InterleavedPushPopSteal)
{
    WorkStealing<int> deque;

    deque.push(1);
    deque.push(2);

    auto v1 = deque.pop();  // LIFO: 2
    ASSERT_TRUE(v1.isSome());
    EXPECT_EQ(v1.value(), 2);

    deque.push(3);
    deque.push(4);

    auto v2 = deque.steal();  // FIFO: 1
    ASSERT_TRUE(v2.isSome());
    EXPECT_EQ(v2.value(), 1);

    auto v3 = deque.pop();  // LIFO: 4
    ASSERT_TRUE(v3.isSome());
    EXPECT_EQ(v3.value(), 4);

    auto v4 = deque.steal();  // FIFO: 3
    ASSERT_TRUE(v4.isSome());
    EXPECT_EQ(v4.value(), 3);

    EXPECT_TRUE(deque.empty());
}

// ============================================================================
// Move Semantics Tests
// ============================================================================

TEST(WorkStealingTest, MoveOnlyType)
{
    WorkStealing<std::unique_ptr<int>> deque;

    deque.push(std::make_unique<int>(42));
    EXPECT_EQ(deque.size(), 1u);

    auto value = deque.pop();
    ASSERT_TRUE(value.isSome());
    ASSERT_NE(value.value(), nullptr);
    EXPECT_EQ(*value.value(), 42);
}

TEST(WorkStealingTest, MoveOnlyTypeSteal)
{
    WorkStealing<std::unique_ptr<int>> deque;

    deque.push(std::make_unique<int>(100));

    auto value = deque.steal();
    ASSERT_TRUE(value.isSome());
    ASSERT_NE(value.value(), nullptr);
    EXPECT_EQ(*value.value(), 100);
}

TEST(WorkStealingTest, StringMove)
{
    WorkStealing<std::string> deque;

    std::string longString(1000, 'x');
    deque.push(std::move(longString));

    auto value = deque.pop();
    ASSERT_TRUE(value.isSome());
    EXPECT_EQ(value.value().size(), 1000u);
}

// ============================================================================
// Dynamic Resizing Tests
// ============================================================================

TEST(WorkStealingTest, GrowFromInitialCapacity)
{
    WorkStealing<int> deque;

    // Initial capacity is 32, push 100 elements to trigger resize
    for (int i = 0; i < 100; ++i) {
        deque.push(i);
    }

    EXPECT_EQ(deque.size(), 100u);

    // Pop all and verify LIFO order
    for (int i = 99; i >= 0; --i) {
        auto value = deque.pop();
        ASSERT_TRUE(value.isSome());
        EXPECT_EQ(value.value(), i);
    }
}

TEST(WorkStealingTest, StealAfterResize)
{
    WorkStealing<int> deque;

    // Push 100 elements to trigger resize
    for (int i = 0; i < 100; ++i) {
        deque.push(i);
    }

    // Steal first 50 (FIFO)
    for (int i = 0; i < 50; ++i) {
        auto value = deque.steal();
        ASSERT_TRUE(value.isSome());
        EXPECT_EQ(value.value(), i);
    }

    // Pop remaining 50 (LIFO)
    for (int i = 99; i >= 50; --i) {
        auto value = deque.pop();
        ASSERT_TRUE(value.isSome());
        EXPECT_EQ(value.value(), i);
    }
}

TEST(WorkStealingTest, MultipleResizes)
{
    WorkStealing<int> deque;

    // Push 1000 elements to trigger multiple resizes (32 → 64 → 128 → 256 → 512 → 1024)
    for (int i = 0; i < 1000; ++i) {
        deque.push(i);
    }

    EXPECT_EQ(deque.size(), 1000u);

    // Verify correctness by popping all
    for (int i = 999; i >= 0; --i) {
        auto value = deque.pop();
        ASSERT_TRUE(value.isSome());
        EXPECT_EQ(value.value(), i);
    }
}

// ============================================================================
// Work-Stealing Scenarios
// ============================================================================

TEST(WorkStealingTest, SingleOwnerSingleThief)
{
    WorkStealing<int> deque;
    std::atomic<int> stolen_sum{0};

    // Owner pushes 1000 elements
    for (int i = 0; i < 1000; ++i) {
        deque.push(i);
    }

    // Thief steals half
    std::thread thief([&]() {
        int sum = 0;
        for (int i = 0; i < 500; ++i) {
            while (true) {
                auto value = deque.steal();
                if (value.isSome()) {
                    sum += value.value();
                    break;
                }
            }
        }
        stolen_sum.store(sum, std::memory_order_release);
    });

    thief.join();

    // Owner pops remaining half
    int owner_sum = 0;
    while (true) {
        auto value = deque.pop();
        if (!value.isSome()) {
            break;
        }
        owner_sum += value.value();
    }

    // Total should be sum of 0..999
    int expected_sum = (1000 * 999) / 2;
    EXPECT_EQ(stolen_sum.load() + owner_sum, expected_sum);
}

TEST(WorkStealingTest, SingleOwnerMultipleThieves)
{
    WorkStealing<int> deque;
    std::atomic<int> total_stolen{0};
    constexpr int kThieves = 4;
    constexpr int kTasks = 1000;

    // Owner pushes tasks
    for (int i = 0; i < kTasks; ++i) {
        deque.push(i);
    }

    // Multiple thieves compete
    std::vector<std::thread> thieves;
    for (int t = 0; t < kThieves; ++t) {
        thieves.emplace_back([&]() {
            int local_sum = 0;
            while (true) {
                auto value = deque.steal();
                if (value.isSome()) {
                    local_sum += value.value();
                } else {
                    // No more work
                    break;
                }
            }
            total_stolen.fetch_add(local_sum, std::memory_order_relaxed);
        });
    }

    for (auto& thief : thieves) {
        thief.join();
    }

    // Verify all tasks stolen
    EXPECT_EQ(total_stolen.load(), (kTasks * (kTasks - 1)) / 2);
}

TEST(WorkStealingTest, OwnerPopVsThiefStealRace)
{
    WorkStealing<int> deque;
    std::atomic<int> pop_count{0};
    std::atomic<int> steal_count{0};
    constexpr int kTasks = 10000;

    // Owner pushes tasks
    for (int i = 0; i < kTasks; ++i) {
        deque.push(i);
    }

    // Owner pops concurrently with thief stealing
    std::thread owner([&]() {
        int count = 0;
        while (true) {
            auto value = deque.pop();
            if (value.isSome()) {
                ++count;
            } else {
                break;
            }
        }
        pop_count.store(count, std::memory_order_release);
    });

    std::thread thief([&]() {
        int count = 0;
        while (true) {
            auto value = deque.steal();
            if (value.isSome()) {
                ++count;
            } else {
                // Try a few more times before giving up
                bool found_work = false;
                for (int retry = 0; retry < 100; ++retry) {
                    auto v = deque.steal();
                    if (v.isSome()) {
                        ++count;
                        found_work = true;
                        break;
                    }
                }
                if (!found_work) {
                    break;
                }
            }
        }
        steal_count.store(count, std::memory_order_release);
    });

    owner.join();
    thief.join();

    // Total should equal kTasks
    EXPECT_EQ(pop_count.load() + steal_count.load(), kTasks);
}

// ============================================================================
// Edge Cases
// ============================================================================

TEST(WorkStealingTest, SingleElementPopVsStealRace)
{
    // This test verifies the critical race condition handling when
    // owner pops and thief steals the last element simultaneously
    constexpr int kIterations = 1000;
    int owner_wins = 0;
    int thief_wins = 0;

    for (int iter = 0; iter < kIterations; ++iter) {
        WorkStealing<int> deque;
        deque.push(42);

        std::atomic<bool> owner_success{false};
        std::atomic<bool> thief_success{false};

        std::thread owner([&]() {
            auto value = deque.pop();
            if (value.isSome()) {
                owner_success.store(true, std::memory_order_release);
            }
        });

        std::thread thief([&]() {
            auto value = deque.steal();
            if (value.isSome()) {
                thief_success.store(true, std::memory_order_release);
            }
        });

        owner.join();
        thief.join();

        // Exactly one should succeed
        int successes = (owner_success.load() ? 1 : 0) + (thief_success.load() ? 1 : 0);
        EXPECT_EQ(successes, 1) << "Iteration " << iter << ": Both or neither succeeded";

        if (owner_success.load())
            ++owner_wins;
        if (thief_success.load())
            ++thief_wins;
    }

    // Both should win sometimes (not deterministic, but statistically likely)
    EXPECT_GT(owner_wins, 0);
    EXPECT_GT(thief_wins, 0);
}

TEST(WorkStealingTest, MultipleThievesCompete)
{
    constexpr int kThieves = 8;
    constexpr int kTasks = 1000;

    WorkStealing<int> deque;

    // Push tasks
    for (int i = 0; i < kTasks; ++i) {
        deque.push(i);
    }

    // Multiple thieves compete for same tasks
    std::vector<std::atomic<int>> stolen_counts(kThieves);
    std::vector<std::thread> thieves;

    for (int t = 0; t < kThieves; ++t) {
        thieves.emplace_back([&, t]() {
            int count = 0;
            while (true) {
                auto value = deque.steal();
                if (value.isSome()) {
                    ++count;
                } else {
                    break;
                }
            }
            stolen_counts[t].store(count, std::memory_order_release);
        });
    }

    for (auto& thief : thieves) {
        thief.join();
    }

    // Verify all tasks stolen
    int total = 0;
    for (const auto& count : stolen_counts) {
        total += count.load();
    }
    EXPECT_EQ(total, kTasks);
}

// ============================================================================
// Performance Tests (Debug Build)
// ============================================================================

TEST(WorkStealingTest, OwnerPushPopLatency)
{
    WorkStealing<int> deque;
    constexpr int kIterations = 10000;

    auto start = std::chrono::high_resolution_clock::now();

    for (int i = 0; i < kIterations; ++i) {
        deque.push(i);
        auto value = deque.pop();
        ASSERT_TRUE(value.isSome());
    }

    auto end = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start);

    double avg_ns = static_cast<double>(duration.count()) / (kIterations * 2);  // push + pop

    // In debug build, expect < 500ns per operation (very relaxed)
    // In release build, should be ~30-50ns
    EXPECT_LT(avg_ns, 500.0) << "Average latency: " << avg_ns << " ns";
}

TEST(WorkStealingTest, ThiefStealLatency)
{
    WorkStealing<int> deque;
    constexpr int kIterations = 10000;

    // Prefill deque
    for (int i = 0; i < kIterations; ++i) {
        deque.push(i);
    }

    auto start = std::chrono::high_resolution_clock::now();

    for (int i = 0; i < kIterations; ++i) {
        auto value = deque.steal();
        ASSERT_TRUE(value.isSome());
    }

    auto end = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start);

    double avg_ns = static_cast<double>(duration.count()) / kIterations;

    // In debug build, expect < 1000ns (very relaxed)
    // In release build, should be ~100-150ns
    EXPECT_LT(avg_ns, 1000.0) << "Average steal latency: " << avg_ns << " ns";
}

// ============================================================================
// Stress Tests
// ============================================================================

TEST(WorkStealingTest, HighContentionStress)
{
    WorkStealing<int> deque;
    std::atomic<bool> stop{false};
    std::atomic<int> total_ops{0};
    constexpr int kDuration_ms = 100;

    // Owner continuously pushes and pops
    std::thread owner([&]() {
        int ops = 0;
        while (!stop.load(std::memory_order_acquire)) {
            deque.push(ops++);
            if (auto value = deque.pop()) {
                // Successfully popped
            }
        }
        total_ops.fetch_add(ops, std::memory_order_relaxed);
    });

    // Multiple thieves continuously steal
    std::vector<std::thread> thieves;
    for (int t = 0; t < 4; ++t) {
        thieves.emplace_back([&]() {
            int ops = 0;
            while (!stop.load(std::memory_order_acquire)) {
                if (deque.steal().isSome()) {
                    ++ops;
                }
            }
            total_ops.fetch_add(ops, std::memory_order_relaxed);
        });
    }

    // Run for duration
    std::this_thread::sleep_for(std::chrono::milliseconds(kDuration_ms));
    stop.store(true, std::memory_order_release);

    owner.join();
    for (auto& thief : thieves) {
        thief.join();
    }

    // Should have done many operations
    EXPECT_GT(total_ops.load(), 1000);
}

TEST(WorkStealingTest, BurstyWorkload)
{
    WorkStealing<int> deque;
    std::atomic<int> total_stolen{0};

    // Owner pushes in bursts
    constexpr int kBursts = 10;
    constexpr int kBurstSize = 100;

    std::thread owner([&]() {
        for (int burst = 0; burst < kBursts; ++burst) {
            // Push burst
            for (int i = 0; i < kBurstSize; ++i) {
                deque.push(burst * kBurstSize + i);
            }

            // Sleep briefly
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    });

    // Thief continuously steals
    std::thread thief([&]() {
        int stolen = 0;
        for (int i = 0; i < kBursts * kBurstSize; ++i) {
            while (true) {
                auto value = deque.steal();
                if (value.isSome()) {
                    ++stolen;
                    break;
                }
                std::this_thread::yield();
            }
        }
        total_stolen.store(stolen, std::memory_order_release);
    });

    owner.join();
    thief.join();

    EXPECT_EQ(total_stolen.load(), kBursts * kBurstSize);
}

}  // namespace

int main(int argc, char** argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
