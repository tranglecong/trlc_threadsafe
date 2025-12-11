// SPDX-License-Identifier: MIT
// Copyright (c) 2025 Trang Le

/**
 * @file bounded_queue_example.cpp
 * @brief Examples demonstrating BoundedQueue with all 5 overflow policies
 *
 * This example shows:
 * 1. Basic producer-consumer pattern
 * 2. All 5 overflow policies in action
 * 3. Timeout operations
 * 4. Real-time data streaming with DropOldest
 */

#include <trlc/threadsafe/containers/bounded_queue.hpp>

#include <chrono>
#include <iostream>
#include <thread>
#include <vector>

using namespace trlc::threadsafe;
using namespace trlc::threadsafe::containers;
using namespace std::chrono_literals;

// ============================================================================
// Example 1: Basic Producer-Consumer with Block Policy
// ============================================================================

void example1_basic_block_policy()
{
    std::cout << "\n=== Example 1: Basic Producer-Consumer (Block Policy) ===\n";

    // Create queue with Block policy (default)
    BoundedQueue<int, 8> queue;

    std::atomic<bool> done{false};

    // Producer thread
    std::thread producer([&]() {
        for (int i = 0; i < 20; ++i) {
            auto result = queue.push(i);
            if (result.isOk()) {
                std::cout << "[Producer] Pushed: " << i << "\n";
            }
            std::this_thread::sleep_for(50ms);
        }
        done = true;
    });

    // Consumer thread
    std::thread consumer([&]() {
        while (!done || !queue.empty()) {
            auto result = queue.pop();
            if (result.isOk()) {
                std::cout << "[Consumer] Popped: " << result.value() << "\n";
            }
            std::this_thread::sleep_for(100ms);
        }
    });

    producer.join();
    consumer.join();

    std::cout << "Final queue size: " << queue.size() << "\n";
}

// ============================================================================
// Example 2: Fail Policy - Handle Backpressure
// ============================================================================

void example2_fail_policy()
{
    std::cout << "\n=== Example 2: Fail Policy - Handle Backpressure ===\n";

    BoundedQueue<int, 4, OverflowPolicy::Fail> queue;

    int pushed = 0;
    int failed = 0;

    // Try to push more items than capacity
    for (int i = 0; i < 10; ++i) {
        auto result = queue.push(i);
        if (result.isOk()) {
            std::cout << "[Push OK] " << i << "\n";
            ++pushed;
        } else {
            std::cout << "[Push FAILED] " << i << " (queue full)\n";
            ++failed;
        }
    }

    std::cout << "\nSummary: " << pushed << " pushed, " << failed << " failed\n";
    std::cout << "Queue size: " << queue.size() << "/" << queue.capacity() << "\n";
}

// ============================================================================
// Example 3: DropNewest Policy - Fast Path
// ============================================================================

void example3_drop_newest()
{
    std::cout << "\n=== Example 3: DropNewest Policy - Best Effort ===\n";

    BoundedQueue<int, 4, OverflowPolicy::DropNewest> queue;

    // Fill queue to capacity
    for (int i = 0; i < 4; ++i) {
        queue.push(i);
    }
    std::cout << "Initial queue (full): ";

    // Try to push more (will be dropped)
    for (int i = 10; i < 13; ++i) {
        auto result = queue.push(i);
        std::cout << "[Push " << i << "] " << (result.isOk() ? "OK" : "Dropped") << "\n";
    }

    std::cout << "\nQueue contents: ";
    while (!queue.empty()) {
        auto result = queue.tryPop();
        if (result.isOk()) {
            std::cout << result.value() << " ";
        }
    }
    std::cout << "\n(Notice: new items 10, 11, 12 were dropped)\n";
}

// ============================================================================
// Example 4: DropOldest Policy - Real-Time Data Stream
// ============================================================================

void example4_drop_oldest_realtime()
{
    std::cout << "\n=== Example 4: DropOldest Policy - Real-Time Sensor Data ===\n";

    BoundedQueue<double, 4, OverflowPolicy::DropOldest> queue;

    // Simulate sensor readings
    std::vector<double> sensor_readings = {
        20.5, 21.0, 21.5, 22.0,  // Fill to capacity
        22.5, 23.0, 23.5         // These will push out old values
    };

    for (double reading : sensor_readings) {
        queue.push(reading);
        std::cout << "[Sensor] Reading: " << reading << "°C (queue size: " << queue.size() << ")\n";
    }

    std::cout << "\nLatest " << queue.size() << " readings: ";
    while (!queue.empty()) {
        auto result = queue.tryPop();
        if (result.isOk()) {
            std::cout << result.value() << "°C ";
        }
    }
    std::cout << "\n(Notice: oldest readings were dropped)\n";
}

// ============================================================================
// Example 5: Overwrite Policy - Circular Buffer
// ============================================================================

void example5_overwrite()
{
    std::cout << "\n=== Example 5: Overwrite Policy - Ring Buffer ===\n";

    BoundedQueue<char, 8, OverflowPolicy::Overwrite> queue;

    // Write more data than capacity (simulates circular buffer)
    std::string data = "ABCDEFGHIJKLMNOP";

    for (char c : data) {
        queue.push(c);
    }

    std::cout << "Wrote " << data.size() << " characters to queue of size " << queue.capacity()
              << "\n";
    std::cout << "Queue contents (last " << queue.size() << " chars): ";

    while (!queue.empty()) {
        auto result = queue.tryPop();
        if (result.isOk()) {
            std::cout << result.value();
        }
    }
    std::cout << "\n";
}

// ============================================================================
// Example 6: Timeout Operations
// ============================================================================

void example6_timeout()
{
    std::cout << "\n=== Example 6: Timeout Operations ===\n";

    BoundedQueue<int, 4> queue;

    // Fill queue
    for (int i = 0; i < 4; ++i) {
        queue.push(i);
    }

    // Try to push with timeout (will fail - queue full)
    std::cout << "[Push with timeout] Attempting to push 99...\n";
    auto push_result = queue.pushFor(99, 100ms);
    if (push_result.isErr()) {
        std::cout << "  Failed: timeout (queue still full)\n";
    }

    // Pop one item
    queue.pop();
    std::cout << "[Pop] Removed one item, space available\n";

    // Now push should succeed
    push_result = queue.pushFor(99, 100ms);
    if (push_result.isOk()) {
        std::cout << "[Push with timeout] Success!\n";
    }

    // Try to pop with timeout from non-empty queue
    auto pop_result = queue.popFor(100ms);
    if (pop_result.isOk()) {
        std::cout << "[Pop with timeout] Got: " << pop_result.value() << "\n";
    }
}

// ============================================================================
// Example 7: Multi-Producer Multi-Consumer (MPMC)
// ============================================================================

void example7_mpmc()
{
    std::cout << "\n=== Example 7: MPMC Pattern ===\n";

    BoundedQueue<int, 16> queue;
    std::atomic<int> total_produced{0};
    std::atomic<int> total_consumed{0};

    const int items_per_producer = 10;
    const int num_producers = 2;
    const int num_consumers = 2;

    // Launch producers
    std::vector<std::thread> producers;
    for (int p = 0; p < num_producers; ++p) {
        producers.emplace_back([&, p]() {
            for (int i = 0; i < items_per_producer; ++i) {
                int value = p * 100 + i;
                queue.push(value);
                ++total_produced;
                std::this_thread::sleep_for(20ms);
            }
        });
    }

    // Launch consumers
    std::atomic<bool> done{false};
    std::vector<std::thread> consumers;
    for (int c = 0; c < num_consumers; ++c) {
        consumers.emplace_back([&, c /*unused*/]() {
            (void)c;
            while (!done || !queue.empty()) {
                auto result = queue.tryPop();
                if (result.isOk()) {
                    ++total_consumed;
                    std::this_thread::sleep_for(30ms);
                } else {
                    std::this_thread::sleep_for(10ms);
                }
            }
        });
    }

    // Wait for producers
    for (auto& t : producers) {
        t.join();
    }
    done = true;

    // Wait for consumers
    for (auto& t : consumers) {
        t.join();
    }

    std::cout << "Produced: " << total_produced << ", Consumed: " << total_consumed << "\n";
    std::cout << "Final queue size: " << queue.size() << "\n";
}

// ============================================================================
// Main
// ============================================================================

int main()
{
    std::cout << "=================================================\n";
    std::cout << "BoundedQueue Examples - All Overflow Policies\n";
    std::cout << "=================================================\n";

    example1_basic_block_policy();
    example2_fail_policy();
    example3_drop_newest();
    example4_drop_oldest_realtime();
    example5_overwrite();
    example6_timeout();
    example7_mpmc();

    std::cout << "\n=================================================\n";
    std::cout << "All examples completed successfully!\n";
    std::cout << "=================================================\n";

    return 0;
}
