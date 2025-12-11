#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

#include "trlc/threadsafe/sync/notification.hpp"

using namespace trlc::threadsafe::sync;
using namespace std::chrono_literals;

class NotificationTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        // Reset any shared state if needed
    }
};

// ============================================================================
// Basic Operations
// ============================================================================

TEST_F(NotificationTest, DefaultConstruction)
{
    Notification notif;
    EXPECT_FALSE(notif.isNotified());
}

TEST_F(NotificationTest, NotifyOne)
{
    Notification notif;
    std::atomic<bool> executed{false};

    std::thread waiter([&] {
        notif.wait();
        executed.store(true);
    });

    std::this_thread::sleep_for(10ms);
    notif.notify();
    waiter.join();

    EXPECT_TRUE(executed.load());
    EXPECT_TRUE(notif.isNotified());
}

TEST_F(NotificationTest, NotifyAll)
{
    Notification notif;
    constexpr int kWaiters = 5;
    std::atomic<int> woken{0};

    std::vector<std::thread> waiters;
    for (int i = 0; i < kWaiters; ++i) {
        waiters.emplace_back([&] {
            notif.wait();
            woken.fetch_add(1);
        });
    }

    std::this_thread::sleep_for(10ms);
    notif.notifyAll();

    for (auto& t : waiters) {
        t.join();
    }

    EXPECT_EQ(kWaiters, woken.load());
    EXPECT_TRUE(notif.isNotified());
}

TEST_F(NotificationTest, AlreadyNotifiedReturnsImmediately)
{
    Notification notif;
    notif.notify();

    auto start = std::chrono::steady_clock::now();
    notif.wait();
    auto elapsed = std::chrono::steady_clock::now() - start;

    // Should return immediately (< 1ms)
    EXPECT_LT(elapsed, 1ms);
    EXPECT_TRUE(notif.isNotified());
}

TEST_F(NotificationTest, IdempotentNotify)
{
    Notification notif;

    notif.notify();
    EXPECT_TRUE(notif.isNotified());

    notif.notify();
    EXPECT_TRUE(notif.isNotified());

    notif.notifyAll();
    EXPECT_TRUE(notif.isNotified());
}

// ============================================================================
// Timeout Operations
// ============================================================================

TEST_F(NotificationTest, WaitForSuccess)
{
    Notification notif;

    std::thread notifier([&] {
        std::this_thread::sleep_for(20ms);
        notif.notify();
    });

    bool result = notif.waitFor(100ms);
    notifier.join();

    EXPECT_TRUE(result);
    EXPECT_TRUE(notif.isNotified());
}

TEST_F(NotificationTest, WaitForTimeout)
{
    Notification notif;

    auto start = std::chrono::steady_clock::now();
    bool result = notif.waitFor(50ms);
    auto elapsed = std::chrono::steady_clock::now() - start;

    EXPECT_FALSE(result);
    EXPECT_FALSE(notif.isNotified());
    EXPECT_GE(elapsed, 45ms);  // Allow some tolerance
    EXPECT_LT(elapsed, 100ms);
}

TEST_F(NotificationTest, WaitForAlreadyNotified)
{
    Notification notif;
    notif.notify();

    auto start = std::chrono::steady_clock::now();
    bool result = notif.waitFor(100ms);
    auto elapsed = std::chrono::steady_clock::now() - start;

    EXPECT_TRUE(result);
    EXPECT_LT(elapsed, 1ms);  // Should be immediate
}

// ============================================================================
// Multiple Waiters
// ============================================================================

TEST_F(NotificationTest, MultipleWaitersAllWake)
{
    Notification notif;
    constexpr int kWaiters = 10;
    std::atomic<int> woken{0};

    std::vector<std::thread> waiters;
    for (int i = 0; i < kWaiters; ++i) {
        waiters.emplace_back([&] {
            notif.wait();
            woken.fetch_add(1);
        });
    }

    std::this_thread::sleep_for(20ms);
    notif.notifyAll();

    for (auto& t : waiters) {
        t.join();
    }

    EXPECT_EQ(kWaiters, woken.load());
}

TEST_F(NotificationTest, NotifyBeforeWaitDoesNotBlock)
{
    Notification notif;
    notif.notify();

    // Multiple threads should all proceed immediately
    constexpr int kThreads = 5;
    std::atomic<int> completed{0};

    std::vector<std::thread> threads;
    for (int i = 0; i < kThreads; ++i) {
        threads.emplace_back([&] {
            notif.wait();
            completed.fetch_add(1);
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    EXPECT_EQ(kThreads, completed.load());
}

// ============================================================================
// Concurrent Notify and Wait
// ============================================================================

TEST_F(NotificationTest, ConcurrentNotifyAndWait)
{
    constexpr int kIterations = 100;

    for (int iter = 0; iter < kIterations; ++iter) {
        Notification notif;
        std::atomic<bool> waiter_started{false};
        std::atomic<bool> waiter_done{false};

        std::thread waiter([&] {
            waiter_started.store(true);
            notif.wait();
            waiter_done.store(true);
        });

        std::thread notifier([&] {
            while (!waiter_started.load()) {
                std::this_thread::yield();
            }
            notif.notify();
        });

        waiter.join();
        notifier.join();

        EXPECT_TRUE(waiter_done.load());
    }
}

// ============================================================================
// Stress Tests
// ============================================================================

TEST_F(NotificationTest, StressTestManyWaiters)
{
    Notification notif;
    constexpr int kWaiters = 50;
    std::atomic<int> woken{0};

    std::vector<std::thread> waiters;
    for (int i = 0; i < kWaiters; ++i) {
        waiters.emplace_back([&] {
            notif.wait();
            woken.fetch_add(1);
        });
    }

    std::this_thread::sleep_for(30ms);
    notif.notifyAll();

    for (auto& t : waiters) {
        t.join();
    }

    EXPECT_EQ(kWaiters, woken.load());
    EXPECT_TRUE(notif.isNotified());
}

TEST_F(NotificationTest, StressTestMixedWaitAndTimeout)
{
    Notification notif;
    constexpr int kThreads = 20;
    std::atomic<int> successful{0};
    std::atomic<int> timedout{0};

    std::vector<std::thread> threads;
    for (int i = 0; i < kThreads; ++i) {
        threads.emplace_back([&, i] {
            bool result;
            if (i % 2 == 0) {
                result = notif.waitFor(100ms);
            } else {
                notif.wait();
                result = true;
            }

            if (result) {
                successful.fetch_add(1);
            } else {
                timedout.fetch_add(1);
            }
        });
    }

    std::this_thread::sleep_for(30ms);
    notif.notifyAll();

    for (auto& t : threads) {
        t.join();
    }

    EXPECT_EQ(kThreads, successful.load());
    EXPECT_EQ(0, timedout.load());
}

// ============================================================================
// Edge Cases
// ============================================================================

TEST_F(NotificationTest, ZeroTimeoutReturnsImmediately)
{
    Notification notif;

    auto start = std::chrono::steady_clock::now();
    bool result = notif.waitFor(0ms);
    auto elapsed = std::chrono::steady_clock::now() - start;

    EXPECT_FALSE(result);
    EXPECT_LT(elapsed, 5ms);
}

TEST_F(NotificationTest, VeryShortTimeout)
{
    Notification notif;

    bool result = notif.waitFor(1ms);

    EXPECT_FALSE(result);
    EXPECT_FALSE(notif.isNotified());
}

TEST_F(NotificationTest, NotifyRaceWithWaitFor)
{
    // Test that notify() racing with waitFor() works correctly
    constexpr int kIterations = 100;
    int successes = 0;

    for (int i = 0; i < kIterations; ++i) {
        Notification notif;

        std::thread notifier([&] {
            std::this_thread::sleep_for(5ms);
            notif.notify();
        });

        bool result = notif.waitFor(50ms);
        notifier.join();

        if (result) {
            ++successes;
        }
    }

    // Most should succeed (allow some tolerance for scheduler variance)
    EXPECT_GT(successes, kIterations * 0.9);
}

// ============================================================================
// Fast Path Verification
// ============================================================================

TEST_F(NotificationTest, FastPathNoLockContention)
{
    Notification notif;
    notif.notify();

    // Multiple threads checking isNotified() should not contend
    constexpr int kThreads = 10;
    constexpr int kChecksPerThread = 1000;
    std::atomic<int> total_checks{0};

    std::vector<std::thread> threads;
    for (int i = 0; i < kThreads; ++i) {
        threads.emplace_back([&] {
            for (int j = 0; j < kChecksPerThread; ++j) {
                if (notif.isNotified()) {
                    total_checks.fetch_add(1);
                }
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    EXPECT_EQ(kThreads * kChecksPerThread, total_checks.load());
}

int main(int argc, char** argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
