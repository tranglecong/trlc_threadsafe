#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <stdexcept>
#include <thread>
#include <vector>

#include "trlc/threadsafe/sync/once.hpp"

using namespace trlc::threadsafe::sync;
using namespace std::chrono_literals;

class OnceTest : public ::testing::Test
{
  protected:
    Once once;
};

// ============================================================================
// Basic Operations
// ============================================================================

TEST_F(OnceTest, DefaultConstructionNotCalled)
{
    EXPECT_FALSE(once.isCalled());
}

TEST_F(OnceTest, CallExecutesFunction)
{
    int value = 0;

    once.call([&] { value = 42; });

    EXPECT_EQ(42, value);
    EXPECT_TRUE(once.isCalled());
}

TEST_F(OnceTest, CallExecutesOnlyOnce)
{
    int call_count = 0;

    once.call([&] { ++call_count; });

    once.call([&] { ++call_count; });

    once.call([&] { ++call_count; });

    EXPECT_EQ(1, call_count);
    EXPECT_TRUE(once.isCalled());
}

TEST_F(OnceTest, MultipleCallersOnlyOneExecutes)
{
    std::atomic<int> call_count{0};
    std::atomic<int> value{0};

    constexpr int kThreads = 10;
    std::vector<std::thread> threads;

    for (int i = 0; i < kThreads; ++i) {
        threads.emplace_back([&, i] {
            once.call([&] {
                call_count.fetch_add(1);
                value.store(i);
                std::this_thread::sleep_for(10ms);
            });
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    EXPECT_EQ(1, call_count.load());
    EXPECT_TRUE(once.isCalled());
}

// ============================================================================
// Exception Safety
// ============================================================================

TEST_F(OnceTest, ExceptionPropagates)
{
    EXPECT_THROW(
        { once.call([] { throw std::runtime_error("test exception"); }); }, std::runtime_error);

    EXPECT_FALSE(once.isCalled());
}

TEST_F(OnceTest, ExceptionAllowsRetry)
{
    int call_count = 0;

    // First call throws
    try {
        once.call([&] {
            ++call_count;
            throw std::runtime_error("first attempt");
        });
    } catch (...) {
        // Expected
    }

    EXPECT_EQ(1, call_count);
    EXPECT_FALSE(once.isCalled());

    // Second call succeeds
    once.call([&] { ++call_count; });

    EXPECT_EQ(2, call_count);
    EXPECT_TRUE(once.isCalled());

    // Third call doesn't execute (already succeeded)
    once.call([&] { ++call_count; });

    EXPECT_EQ(2, call_count);
}

TEST_F(OnceTest, MultipleExceptionsUntilSuccess)
{
    int attempt = 0;

    for (int i = 0; i < 3; ++i) {
        try {
            once.call([&] {
                ++attempt;
                if (attempt < 3) {
                    throw std::runtime_error("not yet");
                }
            });
        } catch (...) {
            // Expected for attempts 1 and 2
        }
    }

    EXPECT_EQ(3, attempt);
    EXPECT_TRUE(once.isCalled());
}

// ============================================================================
// Concurrent Calling
// ============================================================================

TEST_F(OnceTest, ConcurrentCallsOneExecutes)
{
    std::atomic<int> execution_count{0};
    std::atomic<int> thread_id{-1};

    constexpr int kThreads = 20;
    std::vector<std::thread> threads;

    for (int i = 0; i < kThreads; ++i) {
        threads.emplace_back([&, i] {
            once.call([&] {
                execution_count.fetch_add(1);
                thread_id.store(i);
                std::this_thread::sleep_for(5ms);
            });
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    EXPECT_EQ(1, execution_count.load());
    EXPECT_GE(thread_id.load(), 0);
    EXPECT_LT(thread_id.load(), kThreads);
    EXPECT_TRUE(once.isCalled());
}

TEST_F(OnceTest, WaitingThreadsBlockUntilCompletion)
{
    std::atomic<int> started{0};
    std::atomic<int> completed{0};

    constexpr int kThreads = 5;
    std::vector<std::thread> threads;

    for (int i = 0; i < kThreads; ++i) {
        threads.emplace_back([&] {
            started.fetch_add(1);
            once.call([&] { std::this_thread::sleep_for(50ms); });
            completed.fetch_add(1);
        });
    }

    // Wait for all threads to start
    while (started.load() < kThreads) {
        std::this_thread::yield();
    }

    // They should all complete around the same time (after the 50ms)
    for (auto& t : threads) {
        t.join();
    }

    EXPECT_EQ(kThreads, completed.load());
    EXPECT_TRUE(once.isCalled());
}

TEST_F(OnceTest, ExceptionWakesWaitingThreads)
{
    std::atomic<int> exceptions_seen{0};
    std::atomic<bool> first_throws{true};

    constexpr int kThreads = 5;
    std::vector<std::thread> threads;

    for (int i = 0; i < kThreads; ++i) {
        threads.emplace_back([&] {
            try {
                once.call([&] {
                    if (first_throws.load()) {
                        first_throws.store(false);
                        throw std::runtime_error("first throws");
                    }
                });
            } catch (const std::runtime_error&) {
                exceptions_seen.fetch_add(1);
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    // Only the first thread should see the exception
    // Others should succeed after retry
    EXPECT_EQ(1, exceptions_seen.load());
    EXPECT_TRUE(once.isCalled());
}

// ============================================================================
// Complex Scenarios
// ============================================================================

TEST_F(OnceTest, LazyInitializationPattern)
{
    struct Resource {
        int value = 0;
        bool initialized = false;
    };

    Resource* resource = nullptr;

    auto getResource = [&]() -> Resource* {
        once.call([&] { resource = new Resource{42, true}; });
        return resource;
    };

    // Multiple threads get resource
    constexpr int kThreads = 10;
    std::vector<std::thread> threads;
    std::vector<Resource*> results(kThreads);

    for (int i = 0; i < kThreads; ++i) {
        threads.emplace_back([&, i] { results[i] = getResource(); });
    }

    for (auto& t : threads) {
        t.join();
    }

    // All should get the same resource
    for (int i = 0; i < kThreads; ++i) {
        EXPECT_EQ(resource, results[i]);
        EXPECT_EQ(42, results[i]->value);
        EXPECT_TRUE(results[i]->initialized);
    }

    delete resource;
}

TEST_F(OnceTest, FunctionWithReturnValue)
{
    int result = 0;

    once.call([&] { result = 100; });

    EXPECT_EQ(100, result);

    // Subsequent calls don't execute
    once.call([&] { result = 200; });

    EXPECT_EQ(100, result);
}

TEST_F(OnceTest, LambdaCapturesWorkCorrectly)
{
    int external = 10;
    bool executed = false;

    once.call([&external, &executed] {
        external += 5;
        executed = true;
    });

    EXPECT_EQ(15, external);
    EXPECT_TRUE(executed);
}

// ============================================================================
// Stress Tests
// ============================================================================

TEST_F(OnceTest, StressManyThreads)
{
    std::atomic<int> execution_count{0};
    constexpr int kThreads = 100;

    std::vector<std::thread> threads;
    for (int i = 0; i < kThreads; ++i) {
        threads.emplace_back([&] { once.call([&] { execution_count.fetch_add(1); }); });
    }

    for (auto& t : threads) {
        t.join();
    }

    EXPECT_EQ(1, execution_count.load());
    EXPECT_TRUE(once.isCalled());
}

TEST_F(OnceTest, StressRepeatedChecks)
{
    std::atomic<int> value{0};

    once.call([&] { value.store(42); });

    // Many threads repeatedly check isCalled()
    constexpr int kThreads = 10;
    constexpr int kChecksPerThread = 10000;
    std::atomic<int> total_true_checks{0};

    std::vector<std::thread> threads;
    for (int i = 0; i < kThreads; ++i) {
        threads.emplace_back([&] {
            for (int j = 0; j < kChecksPerThread; ++j) {
                if (once.isCalled()) {
                    total_true_checks.fetch_add(1);
                }
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    EXPECT_EQ(kThreads * kChecksPerThread, total_true_checks.load());
}

TEST_F(OnceTest, StressExceptionsAndRetries)
{
    std::atomic<int> attempt{0};
    constexpr int kSuccessAttempt = 50;

    std::vector<std::thread> threads;
    for (int i = 0; i < 100; ++i) {
        threads.emplace_back([&] {
            while (!once.isCalled()) {
                try {
                    once.call([&] {
                        int current = attempt.fetch_add(1);
                        if (current < kSuccessAttempt) {
                            throw std::runtime_error("not yet");
                        }
                    });
                } catch (...) {
                    // Retry
                }
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    EXPECT_TRUE(once.isCalled());
    EXPECT_GE(attempt.load(), kSuccessAttempt);
}

int main(int argc, char** argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
