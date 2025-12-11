#include <trlc/threadsafe/core/time/deadline.hpp>

#include <gtest/gtest.h>

#include <chrono>
#include <thread>

using namespace trlc::threadsafe::core;
using namespace std::chrono_literals;

namespace
{

TEST(DeadlineTest, NeverExpires)
{
    Deadline deadline = Deadline::never();

    EXPECT_TRUE(deadline.isNever());
    EXPECT_FALSE(deadline.hasExpired());

    // Even after time passes, should not expire
    std::this_thread::sleep_for(10ms);
    EXPECT_FALSE(deadline.hasExpired());

    // Time remaining should be maximum
    auto remaining = deadline.timeRemaining();
    EXPECT_EQ(remaining, Deadline::Duration::max());

    // Time point should be maximum
    auto tp = deadline.timePoint();
    EXPECT_EQ(tp, Deadline::TimePoint::max());
}

TEST(DeadlineTest, ImmediateExpiration)
{
    Deadline deadline = Deadline::now();

    EXPECT_FALSE(deadline.isNever());
    EXPECT_TRUE(deadline.hasExpired());

    // Time remaining should be zero or very small
    auto remaining = deadline.timeRemaining();
    EXPECT_LE(remaining, 1ms);
}

TEST(DeadlineTest, FromNowBasic)
{
    Deadline deadline = Deadline::fromNow(50ms);

    EXPECT_FALSE(deadline.isNever());
    EXPECT_FALSE(deadline.hasExpired());

    // Should not be expired immediately
    EXPECT_FALSE(deadline.hasExpired());

    // Wait and check expiration
    std::this_thread::sleep_for(60ms);
    EXPECT_TRUE(deadline.hasExpired());
}

TEST(DeadlineTest, TimeRemaining)
{
    Deadline deadline = Deadline::fromNow(100ms);

    // Initially should have ~100ms remaining
    auto remaining1 = deadline.timeRemaining();
    auto remaining1_ms = std::chrono::duration_cast<std::chrono::milliseconds>(remaining1).count();
    EXPECT_GE(remaining1_ms, 90);  // Allow some timing slack
    EXPECT_LE(remaining1_ms, 100);

    // Wait 50ms
    std::this_thread::sleep_for(50ms);

    // Should have ~50ms remaining
    auto remaining2 = deadline.timeRemaining();
    auto remaining2_ms = std::chrono::duration_cast<std::chrono::milliseconds>(remaining2).count();
    EXPECT_GE(remaining2_ms, 40);  // Allow timing slack
    EXPECT_LE(remaining2_ms, 60);

    // After expiration, should return zero
    std::this_thread::sleep_for(60ms);
    auto remaining3 = deadline.timeRemaining();
    EXPECT_EQ(remaining3, Deadline::Duration::zero());
}

TEST(DeadlineTest, HasExpiredTransition)
{
    Deadline deadline = Deadline::fromNow(50ms);

    // Initially not expired
    EXPECT_FALSE(deadline.hasExpired());

    // Still not expired after 30ms
    std::this_thread::sleep_for(30ms);
    EXPECT_FALSE(deadline.hasExpired());

    // Should be expired after another 30ms (total 60ms)
    std::this_thread::sleep_for(30ms);
    EXPECT_TRUE(deadline.hasExpired());

    // Should remain expired
    EXPECT_TRUE(deadline.hasExpired());
}

TEST(DeadlineTest, TimePointComparison)
{
    Deadline d1 = Deadline::fromNow(50ms);
    Deadline d2 = Deadline::fromNow(100ms);

    auto tp1 = d1.timePoint();
    auto tp2 = d2.timePoint();

    // d1 should expire before d2
    EXPECT_LT(tp1, tp2);
}

TEST(DeadlineTest, FromTimePoint)
{
    auto now = Deadline::Clock::now();
    auto future = now + 50ms;

    Deadline deadline = Deadline::fromTimePoint(future);

    EXPECT_FALSE(deadline.isNever());
    EXPECT_FALSE(deadline.hasExpired());

    // Should match the time point we provided
    EXPECT_EQ(deadline.timePoint(), future);
}

TEST(DeadlineTest, DefaultConstructor)
{
    Deadline deadline;

    // Default constructed deadline should be already expired
    EXPECT_FALSE(deadline.isNever());
    EXPECT_TRUE(deadline.hasExpired());
}

TEST(DeadlineTest, DurationTypes)
{
    // Test with different duration types
    Deadline d1 = Deadline::fromNow(100ms);
    Deadline d2 = Deadline::fromNow(std::chrono::seconds(1));
    Deadline d3 = Deadline::fromNow(std::chrono::microseconds(50000));

    EXPECT_FALSE(d1.hasExpired());
    EXPECT_FALSE(d2.hasExpired());
    EXPECT_FALSE(d3.hasExpired());

    // d3 (50ms) should expire first
    std::this_thread::sleep_for(60ms);
    EXPECT_FALSE(d1.hasExpired());  // 100ms not yet expired
    EXPECT_FALSE(d2.hasExpired());  // 1s not yet expired
    EXPECT_TRUE(d3.hasExpired());   // 50ms expired
}

TEST(DeadlineTest, RetryPattern)
{
    // Simulate a retry loop with deadline
    Deadline deadline = Deadline::fromNow(100ms);
    int attempts = 0;

    while (!deadline.hasExpired()) {
        ++attempts;
        std::this_thread::sleep_for(25ms);
    }

    // Should have made 4-5 attempts in 100ms with 25ms sleep
    EXPECT_GE(attempts, 3);
    EXPECT_LE(attempts, 5);
}

TEST(DeadlineTest, ZeroDuration)
{
    Deadline deadline = Deadline::fromNow(0ms);

    // Zero duration should be expired immediately
    EXPECT_TRUE(deadline.hasExpired());
    EXPECT_EQ(deadline.timeRemaining(), Deadline::Duration::zero());
}

TEST(DeadlineTest, CopyAndMove)
{
    Deadline d1 = Deadline::fromNow(100ms);

    // Copy constructor
    Deadline d2 = d1;
    EXPECT_EQ(d1.timePoint(), d2.timePoint());
    EXPECT_EQ(d1.isNever(), d2.isNever());

    // Move constructor
    Deadline d3 = std::move(d2);
    EXPECT_EQ(d1.timePoint(), d3.timePoint());

    // Copy assignment
    Deadline d4 = Deadline::now();
    d4 = d1;
    EXPECT_EQ(d1.timePoint(), d4.timePoint());
}

}  // namespace
