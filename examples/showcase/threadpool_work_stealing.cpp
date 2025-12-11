/**
 * @file threadpool_work_stealing.cpp
 * @brief Work-stealing ThreadPool demonstration
 * 
 * Demonstrates:
 * - Fire-and-forget task submission
 * - Work-stealing load balancing
 * - Parallel task execution
 * - Graceful shutdown
 */

#include <trlc/threadsafe/exec/thread_pool.hpp>
#include <iostream>
#include <vector>
#include <atomic>
#include <chrono>
#include <thread>
#include <mutex>

using namespace trlc::threadsafe::exec;
using namespace std::chrono_literals;

int main() {
    std::cout << "=== Work-Stealing ThreadPool ===\n\n";

    // Example 1: Basic task submission
    std::cout << "1. Basic Task Submission:\n";
    {
        ThreadPool pool(4);
        std::cout << "   Created pool with 4 threads\n";

        std::atomic<bool> done{false};
        pool.submit([&done]() {
            std::this_thread::sleep_for(100ms);
            std::cout << "   Task executed!\n";
            done = true;
        });

        // Wait for completion
        while (!done.load()) {
            std::this_thread::sleep_for(10ms);
        }
        std::cout << "\n";
        pool.shutdown();
    }

    // Example 2: Parallel computation
    std::cout << "2. Parallel Computation (20 tasks):\n";
    {
        ThreadPool pool(std::thread::hardware_concurrency());
        std::cout << "   Pool size: " << std::thread::hardware_concurrency() << " threads\n";

        std::atomic<int> completed{0};
        std::atomic<int> sum{0};
        
        auto start = std::chrono::steady_clock::now();

        // Submit 20 compute tasks
        for (int i = 0; i < 20; ++i) {
            pool.submit([i, &completed, &sum]() {
                std::this_thread::sleep_for(50ms);  // Simulate work
                sum.fetch_add(i * i);
                completed.fetch_add(1);
            });
        }

        // Wait for all tasks
        while (completed.load() < 20) {
            std::this_thread::sleep_for(10ms);
        }

        auto elapsed = std::chrono::steady_clock::now() - start;
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count();
        
        std::cout << "   Computed sum of squares: " << sum.load() << "\n";
        std::cout << "   Time: " << ms << "ms (parallel)\n\n";

        pool.shutdown();
    }

    // Example 3: Varying workloads (demonstrates work-stealing)
    std::cout << "3. Work-Stealing Demo (varying workloads):\n";
    {
        ThreadPool pool(4);
        
        std::atomic<int> counter{0};
        std::mutex print_mutex;

        // Submit tasks with varying workloads
        for (int i = 0; i < 16; ++i) {
            pool.submit([i, &counter, &print_mutex]() {
                int work_ms = (i % 4 + 1) * 20;  // 20ms, 40ms, 60ms, 80ms
                std::this_thread::sleep_for(std::chrono::milliseconds(work_ms));
                
                int task_num = counter.fetch_add(1) + 1;
                
                std::lock_guard<std::mutex> lock(print_mutex);
                std::cout << "   Task " << i << " done (work=" << work_ms << "ms) "
                          << "[" << task_num << "/16]\n";
            });
        }

        // Wait for completion
        while (counter.load() < 16) {
            std::this_thread::sleep_for(10ms);
        }

        std::cout << "   All tasks completed (load balanced via work-stealing)\n\n";
        pool.shutdown();
    }

    // Example 4: Massive parallel workload
    std::cout << "4. Massive Parallel Workload (1000 tasks):\n";
    {
        ThreadPool pool(8);
        
        std::atomic<int> completed{0};
        std::atomic<long long> total{0};

        auto start = std::chrono::steady_clock::now();

        for (int i = 0; i < 1000; ++i) {
            pool.submit([i, &completed, &total]() {
                // Simulate varying computation
                int result = i * i;
                total.fetch_add(result);
                completed.fetch_add(1);
            });
        }

        // Wait
        while (completed.load() < 1000) {
            std::this_thread::sleep_for(5ms);
        }

        auto elapsed = std::chrono::steady_clock::now() - start;
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count();

        std::cout << "   Processed 1000 tasks\n";
        std::cout << "   Total: " << total.load() << "\n";
        std::cout << "   Time: " << ms << "ms\n";
        std::cout << "   Throughput: " << (1000 * 1000 / ms) << " tasks/sec\n\n";

        pool.shutdown();
    }

    // Example 5: Graceful shutdown
    std::cout << "5. Graceful Shutdown:\n";
    {
        ThreadPool pool(4);
        
        std::atomic<int> started{0};
        std::atomic<int> completed{0};

        // Submit long-running tasks
        for (int i = 0; i < 8; ++i) {
            pool.submit([i, &started, &completed]() {
                started.fetch_add(1);
                std::this_thread::sleep_for(200ms);
                completed.fetch_add(1);
                std::cout << "   Task " << i << " completed\n";
            });
        }

        // Wait a bit for tasks to start
        std::this_thread::sleep_for(50ms);
        
        std::cout << "   Calling shutdown() (will wait for all tasks)...\n";
        pool.shutdown();
        std::cout << "   Shutdown complete!\n";
        std::cout << "   Started: " << started.load() << ", Completed: " << completed.load() << "\n\n";
    }

    std::cout << "=== Key Takeaways ===\n";
    std::cout << "- submit(): Fire-and-forget task submission (<100ns)\n";
    std::cout << "- Work-stealing: Automatic load balancing across threads\n";
    std::cout << "- Thread-local queues: Minimize contention\n";
    std::cout << "- Graceful shutdown(): Waits for all tasks to complete\n";
    std::cout << "- Scales efficiently to hardware_concurrency()\n";

    return 0;
}
