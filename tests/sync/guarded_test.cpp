#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>
#include <vector>

#include "trlc/threadsafe/sync/guarded.hpp"

using namespace trlc::threadsafe::sync;
using namespace std::chrono_literals;

// Test fixture for common setup
class GuardedTest : public ::testing::Test
{
  protected:
    struct Counter {
        int value = 0;

        void increment() { ++value; }

        void add(int n) { value += n; }
    };
};

// ============================================================================
// Basic Operations
// ============================================================================

TEST_F(GuardedTest, DefaultConstruction)
{
    Guarded<int> guarded;

    int value = guarded.with([](const auto& val) { return val; });

    EXPECT_EQ(value, 0);
}

TEST_F(GuardedTest, ConstructionWithValue)
{
    Guarded<int> guarded(42);

    int value = guarded.with([](const auto& val) { return val; });

    EXPECT_EQ(value, 42);
}

TEST_F(GuardedTest, ConstructionWithMultipleArgs)
{
    Guarded<std::pair<int, std::string>> guarded(42, "hello");

    auto [num, str] = guarded.with([](const auto& pair) { return pair; });

    EXPECT_EQ(num, 42);
    EXPECT_EQ(str, "hello");
}

// ============================================================================
// Lambda-Scoped Access (with)
// ============================================================================

TEST_F(GuardedTest, WithMutableAccess)
{
    Guarded<Counter> counter;

    counter.with([](auto& c) {
        c.increment();
        c.increment();
    });

    int value = counter.with([](const auto& c) { return c.value; });

    EXPECT_EQ(value, 2);
}

TEST_F(GuardedTest, WithConstAccess)
{
    const Guarded<int> guarded(100);

    int value = guarded.with([](const auto& val) { return val * 2; });

    EXPECT_EQ(value, 200);
}

TEST_F(GuardedTest, WithReturnValue)
{
    Guarded<std::vector<int>> vec(std::vector<int>{1, 2, 3, 4, 5});

    size_t size = vec.with([](const auto& v) { return v.size(); });

    EXPECT_EQ(size, 5);
}

TEST_F(GuardedTest, WithReturnVoid)
{
    Guarded<int> guarded(0);

    guarded.with([](auto& val) { val = 42; });

    int value = guarded.with([](const auto& val) { return val; });
    EXPECT_EQ(value, 42);
}

TEST_F(GuardedTest, WithExceptionPropagation)
{
    Guarded<int> guarded(0);

    EXPECT_THROW(guarded.with([](auto&) { throw std::runtime_error("test error"); }),
                 std::runtime_error);

    // Verify guarded still works after exception
    int value = guarded.with([](const auto& val) { return val; });
    EXPECT_EQ(value, 0);
}

// ============================================================================
// Manual Locking (lock)
// ============================================================================

TEST_F(GuardedTest, ManualLock)
{
    Guarded<Counter> counter;

    {
        auto guard = counter.lock();
        guard->increment();
        guard->increment();
        EXPECT_EQ(guard->value, 2);
    }  // Lock released here

    int value = counter.with([](const auto& c) { return c.value; });
    EXPECT_EQ(value, 2);
}

TEST_F(GuardedTest, ManualConstLock)
{
    const Guarded<int> guarded(42);

    auto guard = guarded.lock();
    EXPECT_EQ(*guard, 42);
}

TEST_F(GuardedTest, GuardArrowOperator)
{
    Guarded<Counter> counter(Counter{10});

    auto guard = counter.lock();
    guard->add(5);

    EXPECT_EQ(guard->value, 15);
}

TEST_F(GuardedTest, GuardDereferenceOperator)
{
    Guarded<int> guarded(42);

    auto guard = guarded.lock();
    *guard = 100;

    EXPECT_EQ(*guard, 100);
}

// ============================================================================
// Guard Move Semantics
// ============================================================================

TEST_F(GuardedTest, GuardMoveConstructor)
{
    Guarded<int> guarded(42);

    auto guard1 = guarded.lock();
    *guard1 = 100;

    auto guard2 = std::move(guard1);
    EXPECT_EQ(*guard2, 100);

    *guard2 = 200;
    EXPECT_EQ(*guard2, 200);
}

TEST_F(GuardedTest, GuardMoveAssignment)
{
    Guarded<int> guarded(42);

    auto guard1 = guarded.lock();
    *guard1 = 100;

    Guarded<int> other(0);
    auto guard2 = other.lock();

    guard2 = std::move(guard1);
    EXPECT_EQ(*guard2, 100);
}

// ============================================================================
// tryLock
// ============================================================================

TEST_F(GuardedTest, TryLockSuccess)
{
    Guarded<int> guarded(42);

    auto maybe_guard = guarded.tryLock();

    ASSERT_TRUE(maybe_guard.isSome());
    EXPECT_EQ(*maybe_guard.value(), 42);
}

TEST_F(GuardedTest, TryLockFailure)
{
    Guarded<int> guarded(42);

    auto guard1 = guarded.lock();

    // Try to lock while already locked
    auto maybe_guard = guarded.tryLock();

    EXPECT_TRUE(maybe_guard.isNone());
}

TEST_F(GuardedTest, TryLockWithFallback)
{
    Guarded<int> guarded(42);

    auto guard1 = guarded.lock();

    int result = 0;
    auto maybe_guard = guarded.tryLock();
    if (maybe_guard.isSome()) {
        result = *maybe_guard.value();
    } else {
        result = -1;  // Fallback value
    }

    EXPECT_EQ(result, -1);
}

// ============================================================================
// tryLockFor (with std::timed_mutex)
// ============================================================================

TEST_F(GuardedTest, TryLockForSuccess)
{
    Guarded<int, std::timed_mutex> guarded(42);

    auto maybe_guard = guarded.tryLockFor(100ms);

    ASSERT_TRUE(maybe_guard.isSome());
    EXPECT_EQ(*maybe_guard.value(), 42);
}

TEST_F(GuardedTest, TryLockForTimeout)
{
    Guarded<int, std::timed_mutex> guarded(42);

    auto guard1 = guarded.lock();

    auto start = std::chrono::steady_clock::now();
    auto maybe_guard = guarded.tryLockFor(50ms);
    auto elapsed = std::chrono::steady_clock::now() - start;

    EXPECT_TRUE(maybe_guard.isNone());
    EXPECT_GE(elapsed, 50ms);
}

TEST_F(GuardedTest, TryLockForEventualSuccess)
{
    Guarded<int, std::timed_mutex> guarded(42);

    std::thread holder([&] {
        auto guard = guarded.lock();
        std::this_thread::sleep_for(20ms);
    });

    std::this_thread::sleep_for(10ms);

    auto maybe_guard = guarded.tryLockFor(100ms);

    ASSERT_TRUE(maybe_guard.isSome());
    EXPECT_EQ(*maybe_guard.value(), 42);

    holder.join();
}

// ============================================================================
// Concurrent Access
// ============================================================================

TEST_F(GuardedTest, ConcurrentIncrements)
{
    Guarded<int> counter(0);
    constexpr int kThreads = 4;
    constexpr int kIncrementsPerThread = 10000;

    std::vector<std::thread> threads;
    for (int i = 0; i < kThreads; ++i) {
        threads.emplace_back([&] {
            for (int j = 0; j < kIncrementsPerThread; ++j) {
                counter.with([](auto& val) { ++val; });
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    int final_value = counter.with([](const auto& val) { return val; });
    EXPECT_EQ(final_value, kThreads * kIncrementsPerThread);
}

TEST_F(GuardedTest, ConcurrentMixedAccess)
{
    Guarded<std::vector<int>> vec;
    constexpr int kThreads = 8;
    constexpr int kOpsPerThread = 1000;

    std::vector<std::thread> threads;
    for (int i = 0; i < kThreads; ++i) {
        threads.emplace_back([&, i] {
            for (int j = 0; j < kOpsPerThread; ++j) {
                vec.with([i](auto& v) { v.push_back(i); });
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    size_t size = vec.with([](const auto& v) { return v.size(); });
    EXPECT_EQ(size, kThreads * kOpsPerThread);
}

TEST_F(GuardedTest, ConcurrentTryLock)
{
    Guarded<int> guarded(0);
    std::atomic<int> successes{0};
    std::atomic<int> failures{0};

    constexpr int kThreads = 4;
    std::vector<std::thread> threads;

    for (int i = 0; i < kThreads; ++i) {
        threads.emplace_back([&] {
            for (int j = 0; j < 100; ++j) {
                auto maybe_guard = guarded.tryLock();
                if (maybe_guard.isSome()) {
                    ++successes;
                    (*maybe_guard.value())++;
                    std::this_thread::sleep_for(1ms);
                } else {
                    ++failures;
                }
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    int final_value = guarded.with([](const auto& val) { return val; });
    EXPECT_EQ(final_value, successes.load());
    EXPECT_EQ(successes.load() + failures.load(), kThreads * 100);
    EXPECT_GT(failures.load(), 0);  // Should have some contention
}

// ============================================================================
// Stress Tests
// ============================================================================

TEST_F(GuardedTest, StressTestHighContention)
{
    Guarded<Counter> counter;
    constexpr int kThreads = 16;
    constexpr int kOpsPerThread = 5000;

    std::vector<std::thread> threads;
    for (int i = 0; i < kThreads; ++i) {
        threads.emplace_back([&] {
            for (int j = 0; j < kOpsPerThread; ++j) {
                counter.with([](auto& c) { c.increment(); });
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    int final_value = counter.with([](const auto& c) { return c.value; });
    EXPECT_EQ(final_value, kThreads * kOpsPerThread);
}

TEST_F(GuardedTest, StressTestMixedOperations)
{
    Guarded<int, std::timed_mutex> guarded(0);
    std::atomic<int> lock_successes{0};
    std::atomic<int> trylock_successes{0};

    constexpr int kThreads = 8;
    constexpr int kOpsPerThread = 1000;

    std::vector<std::thread> threads;
    for (int i = 0; i < kThreads; ++i) {
        threads.emplace_back([&, i] {
            for (int j = 0; j < kOpsPerThread; ++j) {
                if (i % 2 == 0) {
                    // Even threads use with()
                    guarded.with([&](auto& val) {
                        ++val;
                        ++lock_successes;
                    });
                } else {
                    // Odd threads use tryLockFor()
                    auto maybe_guard = guarded.tryLockFor(10ms);
                    if (maybe_guard.isSome()) {
                        (*maybe_guard.value())++;
                        ++trylock_successes;
                    }
                }
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    int final_value = guarded.with([](const auto& val) { return val; });
    EXPECT_EQ(final_value, lock_successes.load() + trylock_successes.load());
}

// ============================================================================
// Type Safety
// ============================================================================

TEST_F(GuardedTest, ComplexType)
{
    struct Data {
        std::string name;
        std::vector<int> values;

        int compute() const
        {
            int sum = 0;
            for (int v : values)
                sum += v;
            return sum;
        }
    };

    Guarded<Data> guarded(Data{"test", {1, 2, 3, 4, 5}});

    int sum = guarded.with([](const auto& data) { return data.compute(); });

    EXPECT_EQ(sum, 15);

    guarded.with([](auto& data) { data.values.push_back(6); });

    size_t size = guarded.with([](const auto& data) { return data.values.size(); });

    EXPECT_EQ(size, 6);
}

// ============================================================================
// Main
// ============================================================================

int main(int argc, char** argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
