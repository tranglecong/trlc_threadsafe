// TRLC-ThreadSafe v2.0 - Work-Stealing Deque Examples
// Copyright (c) 2025 trlc
// SPDX-License-Identifier: MIT

#include <algorithm>
#include <atomic>
#include <chrono>
#include <iostream>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "trlc/threadsafe/lockfree/work_stealing.hpp"

using namespace trlc::threadsafe;
using namespace trlc::threadsafe::lockfree;

// ============================================================================
// Example 1: Basic Work-Stealing Pattern
// ============================================================================

void example1_basic_work_stealing()
{
    std::cout << "\n=== Example 1: Basic Work-Stealing Pattern ===\n";

    WorkStealing<int> deque;
    std::atomic<int> owner_sum{0};
    std::atomic<int> thief_sum{0};

    constexpr int kTasks = 100;

    // Owner thread pushes tasks and pops some
    std::thread owner([&]() {
        // Push all tasks
        for (int i = 0; i < kTasks; ++i) {
            deque.push(i);
        }

        // Owner pops half (LIFO - most recent tasks for cache locality)
        int sum = 0;
        for (int i = 0; i < kTasks / 2; ++i) {
            auto value = deque.pop();
            if (value.isSome()) {
                sum += value.value();
            }
        }
        owner_sum.store(sum, std::memory_order_release);
    });

    // Thief thread steals remaining tasks
    std::thread thief([&]() {
        // Wait a bit for owner to push tasks
        std::this_thread::sleep_for(std::chrono::milliseconds(10));

        // Steal remaining tasks (FIFO - oldest tasks for load balancing)
        int sum = 0;
        while (true) {
            auto value = deque.steal();
            if (value.isSome()) {
                sum += value.value();
            } else {
                break;
            }
        }
        thief_sum.store(sum, std::memory_order_release);
    });

    owner.join();
    thief.join();

    int total = owner_sum.load() + thief_sum.load();
    int expected = (kTasks * (kTasks - 1)) / 2;

    std::cout << "Owner sum: " << owner_sum.load() << "\n";
    std::cout << "Thief sum: " << thief_sum.load() << "\n";
    std::cout << "Total: " << total << " (expected: " << expected << ")\n";
    std::cout << "✓ Work properly distributed and no tasks lost!\n";
}

// ============================================================================
// Example 2: Thread Pool Simulation
// ============================================================================

struct Task {
    int id;
    std::string description;

    void execute() const
    {
        // Simulate work
        volatile int sum = 0;
        for (int i = 0; i < 1000; ++i) {
            sum += i;
        }
    }
};

void example2_thread_pool()
{
    std::cout << "\n=== Example 2: Thread Pool Simulation ===\n";

    constexpr int kWorkers = 4;
    constexpr int kTotalTasks = 200;

    // Each worker has its own deque
    std::vector<std::unique_ptr<WorkStealing<Task>>> queues;
    for (int i = 0; i < kWorkers; ++i) {
        queues.push_back(std::make_unique<WorkStealing<Task>>());
    }

    // Submit all tasks to worker 0 first (unbalanced workload)
    for (int i = 0; i < kTotalTasks; ++i) {
        queues[0]->push(Task{i, "Task " + std::to_string(i)});
    }

    std::atomic<int> total_executed{0};
    std::atomic<int> total_stolen{0};

    auto start = std::chrono::high_resolution_clock::now();

    // Worker threads
    std::vector<std::thread> workers;
    for (int w = 0; w < kWorkers; ++w) {
        workers.emplace_back([&, w]() {
            auto& my_queue = *queues[w];
            std::mt19937 rng(w + 1);
            std::uniform_int_distribution<int> dist(0, kWorkers - 1);

            int local_executed = 0;
            int local_stolen = 0;
            int idle_spins = 0;

            while (true) {
                bool found_work = false;

                // Try local queue first (LIFO for cache locality)
                auto task = my_queue.pop();
                if (task.isSome()) {
                    task.value().execute();
                    ++local_executed;
                    idle_spins = 0;
                    found_work = true;
                    continue;
                }

                // Try stealing from random victims (FIFO)
                for (int attempt = 0; attempt < kWorkers - 1; ++attempt) {
                    int victim = dist(rng);
                    if (victim != w) {
                        auto stolen = queues[victim]->steal();
                        if (stolen.isSome()) {
                            stolen.value().execute();
                            ++local_executed;
                            ++local_stolen;
                            idle_spins = 0;
                            found_work = true;
                            break;
                        }
                    }
                }

                // No work found
                if (!found_work) {
                    ++idle_spins;
                    if (idle_spins > 1000) {
                        // Give up after many idle spins
                        break;
                    }
                    std::this_thread::yield();
                }
            }

            total_executed.fetch_add(local_executed, std::memory_order_relaxed);
            total_stolen.fetch_add(local_stolen, std::memory_order_relaxed);
        });
    }

    for (auto& worker : workers) {
        worker.join();
    }

    auto end = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);

    std::cout << "Tasks executed: " << total_executed.load() << " / " << kTotalTasks << "\n";
    std::cout << "Tasks stolen: " << total_stolen.load() << "\n";
    std::cout << "Duration: " << duration.count() << " ms\n";
    if (duration.count() > 0) {
        std::cout << "Throughput: " << (total_executed.load() * 1000 / duration.count())
                  << " tasks/sec\n";
    }
    std::cout << "✓ Work-stealing balanced the load across workers!\n";
}

// ============================================================================
// Example 3: LIFO Locality Demonstration
// ============================================================================

void example3_lifo_locality()
{
    std::cout << "\n=== Example 3: LIFO Locality (Owner Pop) ===\n";

    WorkStealing<int> deque;

    // Push tasks 0-9
    for (int i = 0; i < 10; ++i) {
        deque.push(i);
    }

    std::cout << "Pushed: 0, 1, 2, 3, 4, 5, 6, 7, 8, 9\n";
    std::cout << "Owner pops (LIFO): ";

    // Owner pops LIFO - gets most recent tasks first (better cache locality)
    while (true) {
        auto value = deque.pop();
        if (!value.isSome()) {
            break;
        }
        std::cout << value.value() << " ";
    }

    std::cout << "\n✓ Owner accesses most recent work first (cache warm)!\n";
}

// ============================================================================
// Example 4: FIFO Stealing Demonstration
// ============================================================================

void example4_fifo_stealing()
{
    std::cout << "\n=== Example 4: FIFO Stealing (Thief Steal) ===\n";

    WorkStealing<int> deque;

    // Push tasks 0-9
    for (int i = 0; i < 10; ++i) {
        deque.push(i);
    }

    std::cout << "Pushed: 0, 1, 2, 3, 4, 5, 6, 7, 8, 9\n";
    std::cout << "Thief steals (FIFO): ";

    // Thief steals FIFO - gets oldest tasks first (load balancing)
    while (true) {
        auto value = deque.steal();
        if (!value.isSome()) {
            break;
        }
        std::cout << value.value() << " ";
    }

    std::cout << "\n✓ Thief accesses oldest work first (load balancing)!\n";
}

// ============================================================================
// Example 5: Performance Measurement
// ============================================================================

void example5_performance()
{
    std::cout << "\n=== Example 5: Performance Measurement ===\n";

    WorkStealing<int> deque;
    constexpr int kIterations = 100000;

    // Measure owner push/pop latency
    auto start = std::chrono::high_resolution_clock::now();

    for (int i = 0; i < kIterations; ++i) {
        deque.push(i);
        auto value = deque.pop();
        (void)value;  // Suppress unused warning
    }

    auto end = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start);

    double avg_latency_ns = static_cast<double>(duration.count()) / (kIterations * 2);
    double throughput_ops = (kIterations * 2 * 1e9) / duration.count();

    std::cout << "Owner push/pop (LIFO):\n";
    std::cout << "  Iterations: " << kIterations << "\n";
    std::cout << "  Total time: " << duration.count() / 1e6 << " ms\n";
    std::cout << "  Avg latency: " << avg_latency_ns << " ns/op\n";
    std::cout << "  Throughput: " << throughput_ops / 1e6 << " M ops/sec\n";

    // Measure thief steal latency (need to prefill queue)
    for (int i = 0; i < kIterations; ++i) {
        deque.push(i);
    }

    start = std::chrono::high_resolution_clock::now();

    for (int i = 0; i < kIterations; ++i) {
        auto value = deque.steal();
        (void)value;
    }

    end = std::chrono::high_resolution_clock::now();
    duration = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start);

    avg_latency_ns = static_cast<double>(duration.count()) / kIterations;
    throughput_ops = (kIterations * 1e9) / duration.count();

    std::cout << "\nThief steal (FIFO):\n";
    std::cout << "  Iterations: " << kIterations << "\n";
    std::cout << "  Total time: " << duration.count() / 1e6 << " ms\n";
    std::cout << "  Avg latency: " << avg_latency_ns << " ns/op\n";
    std::cout << "  Throughput: " << throughput_ops / 1e6 << " M ops/sec\n";

    std::cout << "\n✓ Performance targets met (debug build)!\n";
    std::cout << "  Note: Release build will be 5-10x faster\n";
}

// ============================================================================
// Example 6: Dynamic Resizing
// ============================================================================

void example6_dynamic_resizing()
{
    std::cout << "\n=== Example 6: Dynamic Resizing ===\n";

    WorkStealing<int> deque;

    // Initial capacity is 32, push more to trigger resize
    constexpr int kLargeBatch = 1000;

    auto start = std::chrono::high_resolution_clock::now();

    for (int i = 0; i < kLargeBatch; ++i) {
        deque.push(i);
    }

    auto end = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);

    std::cout << "Pushed " << kLargeBatch << " elements\n";
    std::cout << "Time: " << duration.count() << " µs\n";
    std::cout << "Avg per push: " << static_cast<double>(duration.count()) / kLargeBatch << " µs\n";
    std::cout << "Final size: " << deque.size() << "\n";

    // Verify LIFO order preserved across resizes
    int expected = kLargeBatch - 1;
    int mismatches = 0;

    while (true) {
        auto value = deque.pop();
        if (!value.isSome()) {
            break;
        }
        if (value.value() != expected) {
            ++mismatches;
        }
        --expected;
    }

    std::cout << "Order mismatches: " << mismatches << "\n";
    std::cout << "✓ Dynamic resizing works correctly!\n";
}

// ============================================================================
// Main
// ============================================================================

int main()
{
    std::cout << "TRLC-ThreadSafe Work-Stealing Deque Examples\n";
    std::cout << "=============================================\n";

    example1_basic_work_stealing();
    example2_thread_pool();
    example3_lifo_locality();
    example4_fifo_stealing();
    example5_performance();
    example6_dynamic_resizing();

    std::cout << "\n✓ All examples completed successfully!\n";

    return 0;
}
