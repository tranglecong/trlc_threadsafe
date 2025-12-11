// TRLC-ThreadSafe v2.0 - Backoff Examples
// Copyright (c) 2025 trlc
// SPDX-License-Identifier: MIT

#include <atomic>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <thread>
#include <vector>

#include "trlc/threadsafe/core/sync/backoff.hpp"

using namespace trlc::threadsafe::core;

// =============================================================================
// Example 1: Basic CAS Retry with Different Backoff Strategies
// =============================================================================

void example_cas_retry()
{
    std::cout << "\n=== Example 1: CAS Retry with Different Backoff Strategies ===\n";

    std::atomic<int> counter{0};
    constexpr int kThreads = 4;
    constexpr int kIncrementsPerThread = 10000;

    // Helper to test a backoff strategy
    auto test_backoff = [&](auto& backoff, const char* name) {
        counter.store(0);

        auto start = std::chrono::high_resolution_clock::now();

        std::vector<std::thread> threads;
        for (int t = 0; t < kThreads; ++t) {
            threads.emplace_back([&counter, &backoff]() {
                auto local_backoff = backoff;  // Copy for thread-local use

                for (int i = 0; i < kIncrementsPerThread; ++i) {
                    int expected = counter.load(std::memory_order_relaxed);

                    while (!counter.compare_exchange_weak(expected, expected + 1,
                                                          std::memory_order_relaxed,
                                                          std::memory_order_relaxed)) {
                        local_backoff.backoff();
                    }

                    local_backoff.reset();
                }
            });
        }

        for (auto& thread : threads) {
            thread.join();
        }

        auto end = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);

        std::cout << std::setw(20) << name << ": " << counter.load() << " increments in "
                  << duration.count() << " ms\n";
    };

    // Test different strategies
    NoBackoff no_backoff;
    test_backoff(no_backoff, "NoBackoff");

    YieldBackoff yield_backoff;
    test_backoff(yield_backoff, "YieldBackoff");

    ExponentialBackoff<1000, 100000> exp_backoff;
    test_backoff(exp_backoff, "ExponentialBackoff");

    SpinThenPark<100> hybrid_backoff;
    test_backoff(hybrid_backoff, "SpinThenPark");
}

// =============================================================================
// Example 2: Adaptive Backoff Based on Contention
// =============================================================================

void example_adaptive_backoff()
{
    std::cout << "\n=== Example 2: Adaptive Backoff Based on Contention ===\n";

    std::atomic<int> shared_value{0};

    // Simulate low contention: 2 threads, infrequent access
    {
        std::cout << "\nLow contention (2 threads, slow rate):\n";
        shared_value.store(0);

        NoBackoff backoff;  // Fast spinning for low contention

        auto start = std::chrono::high_resolution_clock::now();

        std::vector<std::thread> threads;
        for (int t = 0; t < 2; ++t) {
            threads.emplace_back([&]() {
                for (int i = 0; i < 1000; ++i) {
                    int expected = shared_value.load();
                    while (!shared_value.compare_exchange_weak(expected, expected + 1)) {
                        backoff.backoff();
                    }
                    backoff.reset();

                    // Simulate some work
                    std::this_thread::sleep_for(std::chrono::microseconds(10));
                }
            });
        }

        for (auto& thread : threads) {
            thread.join();
        }

        auto end = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);

        std::cout << "  Result: " << shared_value.load() << " in " << duration.count()
                  << " ms (NoBackoff optimal)\n";
    }

    // Simulate high contention: 8 threads, frequent access
    {
        std::cout << "\nHigh contention (8 threads, fast rate):\n";
        shared_value.store(0);

        ExponentialBackoff<1000, 100000> backoff;  // Exponential for high contention

        auto start = std::chrono::high_resolution_clock::now();

        std::vector<std::thread> threads;
        for (int t = 0; t < 8; ++t) {
            threads.emplace_back([&]() {
                auto local_backoff = backoff;
                for (int i = 0; i < 10000; ++i) {
                    int expected = shared_value.load();
                    while (!shared_value.compare_exchange_weak(expected, expected + 1)) {
                        local_backoff.backoff();
                    }
                    local_backoff.reset();
                }
            });
        }

        for (auto& thread : threads) {
            thread.join();
        }

        auto end = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);

        std::cout << "  Result: " << shared_value.load() << " in " << duration.count()
                  << " ms (ExponentialBackoff optimal)\n";
    }
}

// =============================================================================
// Example 3: Backoff Performance Comparison
// =============================================================================

void example_performance_comparison()
{
    std::cout << "\n=== Example 3: Backoff Performance Comparison ===\n";

    std::atomic<int> counter{0};
    constexpr int kThreads = 4;
    constexpr int kOpsPerThread = 50000;

    struct Result {
        const char* name;
        long duration_ms;
        int final_value;
    };

    std::vector<Result> results;

    // Test NoBackoff
    {
        counter.store(0);
        NoBackoff backoff;

        auto start = std::chrono::high_resolution_clock::now();

        std::vector<std::thread> threads;
        for (int t = 0; t < kThreads; ++t) {
            threads.emplace_back([&]() {
                auto local_backoff = backoff;
                for (int i = 0; i < kOpsPerThread; ++i) {
                    int expected = counter.load();
                    while (!counter.compare_exchange_weak(expected, expected + 1)) {
                        local_backoff.backoff();
                    }
                    local_backoff.reset();
                }
            });
        }

        for (auto& thread : threads) {
            thread.join();
        }

        auto end = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);

        results.push_back({"NoBackoff", duration.count(), counter.load()});
    }

    // Test YieldBackoff
    {
        counter.store(0);
        YieldBackoff backoff;

        auto start = std::chrono::high_resolution_clock::now();

        std::vector<std::thread> threads;
        for (int t = 0; t < kThreads; ++t) {
            threads.emplace_back([&]() {
                auto local_backoff = backoff;
                for (int i = 0; i < kOpsPerThread; ++i) {
                    int expected = counter.load();
                    while (!counter.compare_exchange_weak(expected, expected + 1)) {
                        local_backoff.backoff();
                    }
                    local_backoff.reset();
                }
            });
        }

        for (auto& thread : threads) {
            thread.join();
        }

        auto end = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);

        results.push_back({"YieldBackoff", duration.count(), counter.load()});
    }

    // Test SpinThenPark
    {
        counter.store(0);
        SpinThenPark<100> backoff;

        auto start = std::chrono::high_resolution_clock::now();

        std::vector<std::thread> threads;
        for (int t = 0; t < kThreads; ++t) {
            threads.emplace_back([&]() {
                auto local_backoff = backoff;
                for (int i = 0; i < kOpsPerThread; ++i) {
                    int expected = counter.load();
                    while (!counter.compare_exchange_weak(expected, expected + 1)) {
                        local_backoff.backoff();
                    }
                    local_backoff.reset();
                }
            });
        }

        for (auto& thread : threads) {
            thread.join();
        }

        auto end = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);

        results.push_back({"SpinThenPark<100>", duration.count(), counter.load()});
    }

    // Print results
    std::cout << "\nResults (" << kThreads << " threads × " << kOpsPerThread << " ops):\n";
    std::cout << std::string(60, '-') << "\n";
    std::cout << std::setw(20) << "Strategy" << std::setw(15) << "Duration (ms)" << std::setw(15)
              << "Final Value"
              << "\n";
    std::cout << std::string(60, '-') << "\n";

    for (const auto& result : results) {
        std::cout << std::setw(20) << result.name << std::setw(15) << result.duration_ms
                  << std::setw(15) << result.final_value << "\n";
    }
}

// =============================================================================
// Main
// =============================================================================

int main()
{
    std::cout << "TRLC-ThreadSafe Backoff Examples\n";
    std::cout << "=================================\n";

    example_cas_retry();
    example_adaptive_backoff();
    example_performance_comparison();

    std::cout << "\n=== All examples completed successfully ===\n";
    return 0;
}
