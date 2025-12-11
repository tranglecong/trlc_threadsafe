// SPDX-License-Identifier: MIT
// Copyright (c) 2025 Trang Le

#include <trlc/threadsafe/core/time/deadline.hpp>

#include <chrono>
#include <iomanip>
#include <iostream>
#include <thread>

using namespace trlc::threadsafe::core;
using namespace std::chrono_literals;

/**
 * @brief Simulate a retry operation with deadline
 */
void exampleRetryWithDeadline()
{
    std::cout << "\n=== Example 1: Retry with Deadline ===\n";

    Deadline deadline = Deadline::fromNow(100ms);
    int attempts = 0;

    while (!deadline.hasExpired()) {
        ++attempts;

        // Simulate work
        std::this_thread::sleep_for(25ms);

        auto remaining = deadline.timeRemaining();
        auto remaining_ms =
            std::chrono::duration_cast<std::chrono::milliseconds>(remaining).count();

        std::cout << "Attempt " << attempts << ", time remaining: " << remaining_ms << "ms\n";
    }

    std::cout << "Deadline expired after " << attempts << " attempts\n";
}

/**
 * @brief Demonstrate never-expiring deadline
 */
void exampleNeverExpiring()
{
    std::cout << "\n=== Example 2: Never-Expiring Deadline ===\n";

    Deadline infinite = Deadline::never();

    std::cout << "Is never: " << infinite.isNever() << "\n";
    std::cout << "Has expired: " << infinite.hasExpired() << "\n";

    // Simulate infinite timeout (break after 3 iterations)
    int count = 0;
    while (!infinite.hasExpired()) {
        std::cout << "Iteration " << ++count << "\n";
        if (count >= 3) {
            std::cout << "(Breaking manually - deadline would never expire)\n";
            break;
        }
    }
}

/**
 * @brief Demonstrate immediate expiration
 */
void exampleImmediateExpiration()
{
    std::cout << "\n=== Example 3: Immediate Expiration ===\n";

    Deadline immediate = Deadline::now();

    std::cout << "Is never: " << immediate.isNever() << "\n";
    std::cout << "Has expired: " << immediate.hasExpired() << "\n";
    std::cout
        << "Time remaining: "
        << std::chrono::duration_cast<std::chrono::milliseconds>(immediate.timeRemaining()).count()
        << "ms\n";
}

/**
 * @brief Demonstrate deadline comparison pattern
 */
void exampleComparisonPattern()
{
    std::cout << "\n=== Example 4: Comparison Pattern ===\n";

    Deadline d1 = Deadline::fromNow(50ms);
    Deadline d2 = Deadline::fromNow(100ms);

    auto tp1 = d1.timePoint();
    auto tp2 = d2.timePoint();

    std::cout << "d1 expires before d2: " << (tp1 < tp2) << "\n";

    std::this_thread::sleep_for(60ms);

    std::cout << "After 60ms:\n";
    std::cout << "  d1 expired: " << d1.hasExpired() << "\n";
    std::cout << "  d2 expired: " << d2.hasExpired() << "\n";
}

/**
 * @brief Demonstrate realistic timeout pattern
 */
void exampleRealisticTimeout()
{
    std::cout << "\n=== Example 5: Realistic Timeout Pattern ===\n";

    auto acquireLockWithTimeout = [](Deadline deadline) -> bool {
        int attempts = 0;

        while (!deadline.hasExpired()) {
            ++attempts;

            // Simulate lock acquisition attempt
            std::this_thread::sleep_for(20ms);

            // Simulate successful acquisition after 3 attempts
            if (attempts == 3) {
                std::cout << "Lock acquired after " << attempts << " attempts\n";
                return true;
            }

            auto remaining = deadline.timeRemaining();
            auto remaining_ms =
                std::chrono::duration_cast<std::chrono::milliseconds>(remaining).count();

            std::cout << "Attempt " << attempts << " failed, " << remaining_ms << "ms remaining\n";
        }

        std::cout << "Failed to acquire lock (timeout)\n";
        return false;
    };

    // Test 1: Sufficient timeout
    std::cout << "Test 1: 100ms timeout (should succeed)\n";
    Deadline deadline1 = Deadline::fromNow(100ms);
    bool success1 = acquireLockWithTimeout(deadline1);
    std::cout << "Result: " << (success1 ? "SUCCESS" : "FAILURE") << "\n\n";

    // Test 2: Insufficient timeout
    std::cout << "Test 2: 30ms timeout (should fail)\n";
    Deadline deadline2 = Deadline::fromNow(30ms);
    bool success2 = acquireLockWithTimeout(deadline2);
    std::cout << "Result: " << (success2 ? "SUCCESS" : "FAILURE") << "\n";
}

/**
 * @brief Demonstrate deadline with condition variable pattern
 */
void exampleConditionVariablePattern()
{
    std::cout << "\n=== Example 6: Condition Variable Pattern ===\n";

    Deadline deadline = Deadline::fromNow(50ms);

    std::cout << "Simulating wait_until pattern...\n";
    std::cout << "Deadline time point: " << deadline.timePoint().time_since_epoch().count()
              << " ns\n";

    // In real code, you would use: cv.wait_until(lock, deadline.timePoint(), predicate)
    std::this_thread::sleep_for(60ms);

    if (deadline.hasExpired()) {
        std::cout << "Condition variable wait timed out\n";
    } else {
        std::cout << "Condition met before deadline\n";
    }
}

int main()
{
    std::cout << "=================================================\n";
    std::cout << "Deadline Examples - Absolute Timeout Management\n";
    std::cout << "=================================================\n";

    exampleRetryWithDeadline();
    exampleNeverExpiring();
    exampleImmediateExpiration();
    exampleComparisonPattern();
    exampleRealisticTimeout();
    exampleConditionVariablePattern();

    std::cout << "\n=================================================\n";
    std::cout << "All examples completed successfully!\n";
    std::cout << "=================================================\n";

    return 0;
}
