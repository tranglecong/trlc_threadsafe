#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

#include "trlc/threadsafe/sync/event.hpp"

using namespace trlc::threadsafe::sync;
using namespace std::chrono_literals;

// ============================================================================
// Auto-Reset Event Tests
// ============================================================================

class AutoEventTest : public ::testing::Test
{
  protected:
    Event<EventMode::Auto> event;
};

TEST_F(AutoEventTest, DefaultConstructionNotSet)
{
    EXPECT_FALSE(event.isSet());
}

TEST_F(AutoEventTest, InitiallySetConstruction)
{
    Event<EventMode::Auto> evt(true);
    EXPECT_TRUE(evt.isSet());
}

TEST_F(AutoEventTest, SetAndWait)
{
    std::atomic<bool> completed{false};

    std::thread waiter([&] {
        event.wait();
        completed.store(true);
    });

    std::this_thread::sleep_for(10ms);
    event.set();
    waiter.join();

    EXPECT_TRUE(completed.load());
}

TEST_F(AutoEventTest, AutoResetAfterOneWaiter)
{
    event.set();

    std::atomic<int> woken{0};
    std::thread t1([&] {
        event.wait();
        woken.fetch_add(1);
    });
    std::thread t2([&] {
        std::this_thread::sleep_for(50ms);
        if (!event.waitFor(10ms)) {
            // t2 should timeout because event auto-reset after t1
        } else {
            woken.fetch_add(1);
        }
    });

    t1.join();
    t2.join();

    // Only one thread should have been woken by the single set()
    EXPECT_EQ(1, woken.load());
}

TEST_F(AutoEventTest, MultipleSetWakesMultipleWaiters)
{
    constexpr int kWaiters = 3;
    std::atomic<int> woken{0};

    std::vector<std::thread> waiters;
    for (int i = 0; i < kWaiters; ++i) {
        waiters.emplace_back([&] {
            event.wait();
            woken.fetch_add(1);
        });
    }

    std::this_thread::sleep_for(20ms);

    // Set multiple times, each should wake one waiter
    for (int i = 0; i < kWaiters; ++i) {
        event.set();
        std::this_thread::sleep_for(10ms);
    }

    for (auto& t : waiters) {
        t.join();
    }

    EXPECT_EQ(kWaiters, woken.load());
}

TEST_F(AutoEventTest, ResetHasNoEffectInAutoMode)
{
    event.set();
    event.reset();

    // After reset, should need another set to wake waiters
    std::atomic<bool> completed{false};

    std::thread waiter([&] {
        if (event.waitFor(20ms)) {
            completed.store(true);
        }
    });

    event.set();
    waiter.join();

    EXPECT_TRUE(completed.load());
}

TEST_F(AutoEventTest, WaitForTimeout)
{
    auto start = std::chrono::steady_clock::now();
    bool result = event.waitFor(50ms);
    auto elapsed = std::chrono::steady_clock::now() - start;

    EXPECT_FALSE(result);
    EXPECT_GE(elapsed, 45ms);
}

TEST_F(AutoEventTest, WaitForSuccess)
{
    std::thread setter([&] {
        std::this_thread::sleep_for(20ms);
        event.set();
    });

    bool result = event.waitFor(100ms);
    setter.join();

    EXPECT_TRUE(result);
}

// ============================================================================
// Manual-Reset Event Tests
// ============================================================================

class ManualEventTest : public ::testing::Test
{
  protected:
    Event<EventMode::Manual> event;
};

TEST_F(ManualEventTest, DefaultConstructionNotSet)
{
    EXPECT_FALSE(event.isSet());
}

TEST_F(ManualEventTest, InitiallySetConstruction)
{
    Event<EventMode::Manual> evt(true);
    EXPECT_TRUE(evt.isSet());
}

TEST_F(ManualEventTest, SetWakesAllWaiters)
{
    constexpr int kWaiters = 10;
    std::atomic<int> woken{0};

    std::vector<std::thread> waiters;
    for (int i = 0; i < kWaiters; ++i) {
        waiters.emplace_back([&] {
            event.wait();
            woken.fetch_add(1);
        });
    }

    std::this_thread::sleep_for(20ms);
    event.set();

    for (auto& t : waiters) {
        t.join();
    }

    EXPECT_EQ(kWaiters, woken.load());
    EXPECT_TRUE(event.isSet());
}

TEST_F(ManualEventTest, StaysSetUntilReset)
{
    event.set();

    EXPECT_TRUE(event.isSet());

    // Multiple waiters should all proceed immediately
    constexpr int kWaiters = 5;
    std::atomic<int> completed{0};

    std::vector<std::thread> waiters;
    for (int i = 0; i < kWaiters; ++i) {
        waiters.emplace_back([&] {
            event.wait();
            completed.fetch_add(1);
        });
    }

    for (auto& t : waiters) {
        t.join();
    }

    EXPECT_EQ(kWaiters, completed.load());
    EXPECT_TRUE(event.isSet());
}

TEST_F(ManualEventTest, ResetMakesWaitersBlock)
{
    event.set();
    EXPECT_TRUE(event.isSet());

    event.reset();
    EXPECT_FALSE(event.isSet());

    std::atomic<bool> completed{false};

    std::thread waiter([&] {
        event.wait();
        completed.store(true);
    });

    std::this_thread::sleep_for(20ms);
    EXPECT_FALSE(completed.load());

    event.set();
    waiter.join();

    EXPECT_TRUE(completed.load());
}

TEST_F(ManualEventTest, SetResetCycle)
{
    for (int i = 0; i < 5; ++i) {
        event.set();
        EXPECT_TRUE(event.isSet());

        event.reset();
        EXPECT_FALSE(event.isSet());
    }
}

TEST_F(ManualEventTest, MultipleWaitersAfterReset)
{
    event.set();
    event.reset();

    constexpr int kWaiters = 5;
    std::atomic<int> woken{0};

    std::vector<std::thread> waiters;
    for (int i = 0; i < kWaiters; ++i) {
        waiters.emplace_back([&] {
            event.wait();
            woken.fetch_add(1);
        });
    }

    std::this_thread::sleep_for(20ms);
    event.set();

    for (auto& t : waiters) {
        t.join();
    }

    EXPECT_EQ(kWaiters, woken.load());
}

TEST_F(ManualEventTest, WaitForSuccess)
{
    std::thread setter([&] {
        std::this_thread::sleep_for(20ms);
        event.set();
    });

    bool result = event.waitFor(100ms);
    setter.join();

    EXPECT_TRUE(result);
    EXPECT_TRUE(event.isSet());
}

TEST_F(ManualEventTest, WaitForTimeout)
{
    auto start = std::chrono::steady_clock::now();
    bool result = event.waitFor(50ms);
    auto elapsed = std::chrono::steady_clock::now() - start;

    EXPECT_FALSE(result);
    EXPECT_FALSE(event.isSet());
    EXPECT_GE(elapsed, 45ms);
}

// ============================================================================
// Concurrent Access Tests
// ============================================================================

TEST(EventConcurrentTest, AutoEventHighContention)
{
    // Test concurrent set() calls with multiple waiters
    Event<EventMode::Auto> event;
    constexpr int kWaiters = 10;
    constexpr int kSets = 10;
    std::atomic<int> woken{0};

    std::vector<std::thread> waiters;
    for (int i = 0; i < kWaiters; ++i) {
        waiters.emplace_back([&] {
            event.wait();
            woken.fetch_add(1);
        });
    }

    std::this_thread::sleep_for(20ms);

    // Set multiple times to wake all waiters
    for (int i = 0; i < kSets; ++i) {
        event.set();
        std::this_thread::sleep_for(2ms);
    }

    for (auto& t : waiters) {
        t.join();
    }

    EXPECT_EQ(kWaiters, woken.load());
}

TEST(EventConcurrentTest, ManualEventConcurrentSetReset)
{
    Event<EventMode::Manual> event;
    constexpr int kIterations = 50;
    std::atomic<int> successful_waits{0};

    std::thread setter_resetter([&] {
        for (int i = 0; i < kIterations; ++i) {
            event.set();
            std::this_thread::sleep_for(10ms);
            event.reset();
            std::this_thread::sleep_for(5ms);
        }
    });

    std::vector<std::thread> waiters;
    for (int i = 0; i < 4; ++i) {
        waiters.emplace_back([&] {
            for (int j = 0; j < kIterations; ++j) {
                if (event.waitFor(30ms)) {
                    successful_waits.fetch_add(1);
                }
            }
        });
    }

    setter_resetter.join();
    for (auto& t : waiters) {
        t.join();
    }

    // Most waits should succeed (at least 75%)
    EXPECT_GT(successful_waits.load(), kIterations * 3);
}

// ============================================================================
// Edge Cases
// ============================================================================

TEST(EventEdgeCaseTest, AutoEventZeroTimeout)
{
    Event<EventMode::Auto> event;

    auto start = std::chrono::steady_clock::now();
    bool result = event.waitFor(0ms);
    auto elapsed = std::chrono::steady_clock::now() - start;

    EXPECT_FALSE(result);
    EXPECT_LT(elapsed, 5ms);
}

TEST(EventEdgeCaseTest, ManualEventAlreadySetReturnsImmediately)
{
    Event<EventMode::Manual> event(true);

    auto start = std::chrono::steady_clock::now();
    event.wait();
    auto elapsed = std::chrono::steady_clock::now() - start;

    EXPECT_LT(elapsed, 1ms);
}

TEST(EventEdgeCaseTest, AutoEventRaceCondition)
{
    // Test that auto-reset race conditions are handled correctly
    constexpr int kIterations = 50;
    int successes = 0;

    for (int i = 0; i < kIterations; ++i) {
        Event<EventMode::Auto> event;
        std::atomic<bool> waiter_ready{false};

        std::thread waiter([&] {
            waiter_ready.store(true);
            event.wait();
        });

        // Wait for waiter to be ready
        while (!waiter_ready.load()) {
            std::this_thread::yield();
        }

        event.set();
        waiter.join();
        ++successes;
    }

    EXPECT_EQ(kIterations, successes);
}

// ============================================================================
// Stress Tests
// ============================================================================

TEST(EventStressTest, ManualEventManyWaiters)
{
    Event<EventMode::Manual> event;
    constexpr int kWaiters = 100;
    std::atomic<int> woken{0};

    std::vector<std::thread> waiters;
    for (int i = 0; i < kWaiters; ++i) {
        waiters.emplace_back([&] {
            event.wait();
            woken.fetch_add(1);
        });
    }

    std::this_thread::sleep_for(30ms);
    event.set();

    for (auto& t : waiters) {
        t.join();
    }

    EXPECT_EQ(kWaiters, woken.load());
}

TEST(EventStressTest, AutoEventRepeatedSetWait)
{
    Event<EventMode::Auto> work_event;
    Event<EventMode::Auto> ready_event;
    constexpr int kIterations = 200;
    std::atomic<int> completed{0};

    std::thread worker([&] {
        for (int i = 0; i < kIterations; ++i) {
            ready_event.set();  // Signal we're ready
            work_event.wait();  // Wait for work
            completed.fetch_add(1);
        }
    });

    for (int i = 0; i < kIterations; ++i) {
        ready_event.wait();  // Wait for worker to be ready
        work_event.set();    // Signal work available
    }

    worker.join();
    EXPECT_EQ(kIterations, completed.load());
}

int main(int argc, char** argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
