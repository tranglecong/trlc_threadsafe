#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

#include "trlc/threadsafe/core/sync/backoff.hpp"

using namespace trlc::threadsafe::core;

// =============================================================================
// NoBackoff Tests
// =============================================================================

TEST(NoBackoffTest, BasicOperation)
{
    NoBackoff backoff;

    // backoff() should complete quickly
    auto start = std::chrono::high_resolution_clock::now();
    for (int i = 0; i < 100; ++i) {
        backoff.backoff();
    }
    auto end = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);

    // Should be very fast (< 10μs for 100 pauses)
    EXPECT_LT(duration.count(), 10);
}

TEST(NoBackoffTest, ResetIsNoOp)
{
    NoBackoff backoff;
    backoff.backoff();
    backoff.reset();    // Should not throw or crash
    backoff.backoff();  // Should still work
}

TEST(NoBackoffTest, CASRetryPattern)
{
    std::atomic<int> counter{0};
    NoBackoff backoff;
    int expected = 0;

    // Simulate CAS retry loop
    int attempts = 0;
    while (attempts < 10) {
        expected = counter.load();
        if (counter.compare_exchange_weak(expected, expected + 1)) {
            backoff.reset();
            break;
        }
        backoff.backoff();
        ++attempts;
    }

    EXPECT_EQ(counter.load(), 1);
    EXPECT_LT(attempts, 10);
}

// =============================================================================
// YieldBackoff Tests
// =============================================================================

TEST(YieldBackoffTest, BasicOperation)
{
    YieldBackoff backoff;

    EXPECT_EQ(backoff.attempts(), 0u);

    backoff.backoff();
    EXPECT_EQ(backoff.attempts(), 1u);

    backoff.backoff();
    EXPECT_EQ(backoff.attempts(), 2u);
}

TEST(YieldBackoffTest, Reset)
{
    YieldBackoff backoff;

    backoff.backoff();
    backoff.backoff();
    EXPECT_EQ(backoff.attempts(), 2u);

    backoff.reset();
    EXPECT_EQ(backoff.attempts(), 0u);
}

TEST(YieldBackoffTest, YieldTakesTime)
{
    YieldBackoff backoff;

    // Yielding should take some time (more than just CPU pause)
    auto start = std::chrono::high_resolution_clock::now();
    for (int i = 0; i < 10; ++i) {
        backoff.backoff();
    }
    auto end = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);

    // Should take longer than NoBackoff (at least a few microseconds)
    EXPECT_GT(duration.count(), 1);
}

TEST(YieldBackoffTest, ConcurrentCASRetry)
{
    std::atomic<int> counter{0};
    constexpr int kThreads = 4;
    constexpr int kIncrementsPerThread = 100;

    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&counter]() {
            YieldBackoff backoff;
            for (int i = 0; i < kIncrementsPerThread; ++i) {
                int expected;
                do {
                    expected = counter.load();
                    backoff.backoff();
                } while (!counter.compare_exchange_weak(expected, expected + 1));
                backoff.reset();
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    EXPECT_EQ(counter.load(), kThreads * kIncrementsPerThread);
}

// =============================================================================
// ExponentialBackoff Tests
// =============================================================================

TEST(ExponentialBackoffTest, BasicOperation)
{
    ExponentialBackoff<1000, 1000000> backoff;  // 1μs to 1ms

    EXPECT_EQ(backoff.attempts(), 0u);
    EXPECT_EQ(backoff.currentDelay(), 1000u);
}

TEST(ExponentialBackoffTest, ExponentialGrowth)
{
    ExponentialBackoff<1000, 1000000> backoff;  // 1μs to 1ms

    EXPECT_EQ(backoff.currentDelay(), 1000u);

    backoff.backoff();
    EXPECT_EQ(backoff.attempts(), 1u);
    EXPECT_EQ(backoff.currentDelay(), 2000u);

    backoff.backoff();
    EXPECT_EQ(backoff.attempts(), 2u);
    EXPECT_EQ(backoff.currentDelay(), 4000u);

    backoff.backoff();
    EXPECT_EQ(backoff.attempts(), 3u);
    EXPECT_EQ(backoff.currentDelay(), 8000u);
}

TEST(ExponentialBackoffTest, MaxDelayClamp)
{
    ExponentialBackoff<1000, 16000> backoff;  // 1μs to 16μs

    // Grow exponentially: 1k, 2k, 4k, 8k, 16k, 32k (clamped to 16k)
    backoff.backoff();  // 1k
    backoff.backoff();  // 2k
    backoff.backoff();  // 4k
    backoff.backoff();  // 8k
    backoff.backoff();  // 16k
    backoff.backoff();  // Should stay at 16k

    EXPECT_EQ(backoff.currentDelay(), 16000u);
    EXPECT_EQ(backoff.attempts(), 6u);
}

TEST(ExponentialBackoffTest, Reset)
{
    ExponentialBackoff<1000, 1000000> backoff;

    backoff.backoff();
    backoff.backoff();
    backoff.backoff();

    EXPECT_GT(backoff.currentDelay(), 1000u);
    EXPECT_EQ(backoff.attempts(), 3u);

    backoff.reset();

    EXPECT_EQ(backoff.currentDelay(), 1000u);
    EXPECT_EQ(backoff.attempts(), 0u);
}

TEST(ExponentialBackoffTest, ActualDelay)
{
    ExponentialBackoff<10000, 100000> backoff;  // 10μs to 100μs

    // First backoff should take at least 10μs
    auto start = std::chrono::high_resolution_clock::now();
    backoff.backoff();
    auto end = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);

    // Allow some tolerance for scheduler overhead
    EXPECT_GE(duration.count(), 5);  // At least 5μs (half of target)
}

TEST(ExponentialBackoffTest, TemplateParameters)
{
    // Test with different template parameters
    ExponentialBackoff<100, 1000> short_backoff;
    EXPECT_EQ(short_backoff.currentDelay(), 100u);

    ExponentialBackoff<1000000, 10000000> long_backoff;
    EXPECT_EQ(long_backoff.currentDelay(), 1000000u);
}

// =============================================================================
// SpinThenPark Tests
// =============================================================================

TEST(SpinThenParkTest, BasicOperation)
{
    SpinThenPark<100> backoff;

    EXPECT_EQ(backoff.attempts(), 0u);
    EXPECT_TRUE(backoff.isSpinning());
}

TEST(SpinThenParkTest, SpinPhase)
{
    SpinThenPark<50> backoff;

    // First 50 attempts should spin
    for (size_t i = 0; i < 50; ++i) {
        EXPECT_TRUE(backoff.isSpinning());
        backoff.backoff();
        EXPECT_EQ(backoff.attempts(), i + 1);
    }

    // After 50, should start yielding
    EXPECT_FALSE(backoff.isSpinning());
}

TEST(SpinThenParkTest, YieldPhase)
{
    SpinThenPark<10> backoff;

    // Spin 10 times
    for (size_t i = 0; i < 10; ++i) {
        backoff.backoff();
    }

    EXPECT_EQ(backoff.attempts(), 10u);
    EXPECT_FALSE(backoff.isSpinning());

    // Now should yield
    auto start = std::chrono::high_resolution_clock::now();
    backoff.backoff();
    auto end = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);

    // Yield should take some time
    EXPECT_GT(duration.count(), 0);
}

TEST(SpinThenParkTest, Reset)
{
    SpinThenPark<50> backoff;

    // Advance past spin phase
    for (size_t i = 0; i < 100; ++i) {
        backoff.backoff();
    }

    EXPECT_FALSE(backoff.isSpinning());
    EXPECT_EQ(backoff.attempts(), 100u);

    // Reset should go back to spinning
    backoff.reset();

    EXPECT_TRUE(backoff.isSpinning());
    EXPECT_EQ(backoff.attempts(), 0u);
}

TEST(SpinThenParkTest, TemplateParameters)
{
    SpinThenPark<10> short_spin;
    SpinThenPark<1000> long_spin;

    for (size_t i = 0; i < 10; ++i) {
        short_spin.backoff();
    }
    EXPECT_FALSE(short_spin.isSpinning());

    for (size_t i = 0; i < 10; ++i) {
        long_spin.backoff();
    }
    EXPECT_TRUE(long_spin.isSpinning());
}

TEST(SpinThenParkTest, ConcurrentAccess)
{
    std::atomic<int> counter{0};
    constexpr int kThreads = 4;
    constexpr int kIncrementsPerThread = 100;

    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&counter]() {
            SpinThenPark<100> backoff;
            for (int i = 0; i < kIncrementsPerThread; ++i) {
                int expected;
                do {
                    expected = counter.load();
                    backoff.backoff();
                } while (!counter.compare_exchange_weak(expected, expected + 1));
                backoff.reset();
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    EXPECT_EQ(counter.load(), kThreads * kIncrementsPerThread);
}

// =============================================================================
// Performance Comparison Tests
// =============================================================================

TEST(BackoffPerformanceTest, CompareStrategies)
{
    constexpr int kIterations = 1000;

    // NoBackoff - fastest but most CPU intensive
    {
        NoBackoff backoff;
        auto start = std::chrono::high_resolution_clock::now();
        for (int i = 0; i < kIterations; ++i) {
            backoff.backoff();
        }
        auto end = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);
        std::cout << "NoBackoff: " << duration.count() << " μs\n";
        EXPECT_LT(duration.count(), 100);  // Should be very fast
    }

    // YieldBackoff - moderate
    {
        YieldBackoff backoff;
        auto start = std::chrono::high_resolution_clock::now();
        for (int i = 0; i < kIterations; ++i) {
            backoff.backoff();
        }
        auto end = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);
        std::cout << "YieldBackoff: " << duration.count() << " μs\n";
        // Yields take variable time
    }

    // SpinThenPark - hybrid
    {
        SpinThenPark<100> backoff;
        auto start = std::chrono::high_resolution_clock::now();
        for (int i = 0; i < kIterations; ++i) {
            backoff.backoff();
            if (i % 200 == 199) {
                backoff.reset();  // Reset every 200 iterations
            }
        }
        auto end = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);
        std::cout << "SpinThenPark: " << duration.count() << " μs\n";
    }
}

// =============================================================================
// Recommended Strategies Tests
// =============================================================================

TEST(BackoffRecommendationsTest, TypeAliases)
{
    using namespace backoff_recommendations;

    // Test that all recommended types are valid
    RealTime real_time;
    LowContention low;
    ModerateContention moderate;
    HighContention high;
    PowerSaving power;
    Default def;

    // All should implement the backoff interface
    real_time.backoff();
    low.backoff();
    moderate.backoff();
    high.backoff();
    power.backoff();
    def.backoff();
}

int main(int argc, char** argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
