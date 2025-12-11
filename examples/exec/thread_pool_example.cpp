#include <trlc/threadsafe/exec/thread_pool.hpp>

#include <chrono>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <numeric>
#include <thread>
#include <unordered_map>
#include <vector>

using namespace trlc::threadsafe::exec;
using namespace std::chrono_literals;

// Example 1: Basic usage
void basicExample()
{
    std::cout << "=== Basic Usage ===\n";

    ThreadPool pool(4);

    for (int i = 0; i < 10; ++i) {
        pool.submit([i] {
            std::cout << "Task " << i << " executing on thread " << std::this_thread::get_id()
                      << "\n";
        });
    }

    pool.shutdown();  // Waits for all tasks to complete
    std::cout << "All tasks completed\n\n";
}

// Example 2: Parallel computation
void parallelComputationExample()
{
    std::cout << "=== Parallel Computation ===\n";

    ThreadPool pool(4);

    std::vector<int> data(1000);
    std::iota(data.begin(), data.end(), 1);  // Fill with 1, 2, 3, ...

    std::atomic<long long> sum{0};

    // Divide work into chunks
    size_t chunk_size = data.size() / pool.size();

    for (size_t i = 0; i < pool.size(); ++i) {
        size_t start = i * chunk_size;
        size_t end = (i == pool.size() - 1) ? data.size() : start + chunk_size;

        pool.submit([&data, &sum, start, end] {
            long long local_sum = 0;
            for (size_t j = start; j < end; ++j) {
                local_sum += data[j];
            }
            sum.fetch_add(local_sum);
        });
    }

    pool.shutdown();

    long long expected = (1000 * 1001) / 2;  // Gauss formula
    std::cout << "Sum: " << sum.load() << " (expected: " << expected << ")\n";
    std::cout << "Correct: " << (sum.load() == expected ? "Yes" : "No") << "\n\n";
}

// Example 3: Batch processing
void batchProcessingExample()
{
    std::cout << "=== Batch Processing ===\n";

    ThreadPool pool(4);

    std::vector<int> data(100);
    std::iota(data.begin(), data.end(), 1);

    std::atomic<int> sum{0};
    std::atomic<int> processed{0};

    // Process data in batches
    constexpr size_t batch_size = 10;
    for (size_t i = 0; i < data.size(); i += batch_size) {
        size_t end = std::min(i + batch_size, data.size());

        pool.submit([&data, &sum, &processed, i, end] {
            int local_sum = 0;
            for (size_t j = i; j < end; ++j) {
                local_sum += data[j];
            }
            sum.fetch_add(local_sum);
            processed.fetch_add(static_cast<int>(end - i));
        });
    }

    pool.shutdown();

    std::cout << "Processed " << processed.load() << " items\n";
    std::cout << "Sum: " << sum.load() << "\n\n";
}

// Example 4: Mixed duration tasks
void mixedDurationExample()
{
    std::cout << "=== Mixed Duration Tasks ===\n";

    ThreadPool pool(4);

    std::atomic<int> completed{0};

    auto start = std::chrono::steady_clock::now();

    // Submit fast and slow tasks
    for (int i = 0; i < 20; ++i) {
        if (i % 5 == 0) {
            // Slow task
            pool.submit([&completed, i] {
                std::this_thread::sleep_for(50ms);
                completed.fetch_add(1);
                std::cout << "Slow task " << i << " completed\n";
            });
        } else {
            // Fast task
            pool.submit([&completed, i] {
                completed.fetch_add(1);
                std::cout << "Fast task " << i << " completed\n";
            });
        }
    }

    pool.shutdown();

    auto duration = std::chrono::steady_clock::now() - start;

    std::cout << "Completed " << completed.load() << " tasks in "
              << std::chrono::duration_cast<std::chrono::milliseconds>(duration).count()
              << "ms\n\n";
}

// Example 5: Exception handling
void exceptionHandlingExample()
{
    std::cout << "=== Exception Handling ===\n";

    ThreadPool pool(4);

    std::atomic<int> success{0};
    std::atomic<int> failed{0};

    for (int i = 0; i < 10; ++i) {
        pool.submit([&success, &failed, i] {
            try {
                if (i % 3 == 0) {
                    throw std::runtime_error("Simulated error");
                }
                success.fetch_add(1);
            } catch (const std::exception& e) {
                failed.fetch_add(1);
            }
        });
    }

    pool.shutdown();

    std::cout << "Successful tasks: " << success.load() << "\n";
    std::cout << "Failed tasks: " << failed.load() << "\n\n";
}

// Example 6: Work-stealing demonstration
void workStealingExample()
{
    std::cout << "=== Work-Stealing Demonstration ===\n";

    ThreadPool pool(4);

    // Map thread IDs to worker indices
    std::mutex map_mutex;
    std::unordered_map<std::thread::id, size_t> thread_to_worker;
    std::vector<std::atomic<int>> worker_counts(pool.size());

    // Scenario 1: Uniform tasks - should balance well
    std::cout << "Scenario 1: Uniform tasks (200 tasks, ~10us each)\n";
    for (int i = 0; i < 200; ++i) {
        pool.submit([&map_mutex, &thread_to_worker, &worker_counts] {
            // Moderate uniform work (~10us allows stealing to rebalance)
            volatile int sum = 0;
            for (int j = 0; j < 1000; ++j) {
                sum += j;
            }

            // Track which worker executed this task
            auto tid = std::this_thread::get_id();
            size_t worker_idx;
            {
                std::lock_guard<std::mutex> lock(map_mutex);
                auto it = thread_to_worker.find(tid);
                if (it == thread_to_worker.end()) {
                    worker_idx = thread_to_worker.size();
                    thread_to_worker[tid] = worker_idx;
                } else {
                    worker_idx = it->second;
                }
            }
            worker_counts[worker_idx].fetch_add(1);
        });
    }

    pool.shutdown();

    std::cout << "Tasks executed per worker:\n";
    int total = 0;
    for (size_t i = 0; i < worker_counts.size(); ++i) {
        int count = worker_counts[i].load();
        double percentage = (count * 100.0) / 200.0;
        std::cout << "  Worker " << i << ": " << count << " tasks (" << std::fixed
                  << std::setprecision(1) << percentage << "%\n";
        total += count;
    }
    std::cout << "Total: " << total << " / 200\n";
    std::cout << "Expected: ~50 tasks per worker (25% ideal)\n";
    std::cout << "Typical: 40-60 tasks per worker (20-30% variance)\n\n";

    std::cout << "Taskflow-Inspired Work-Stealing Features:" << std::endl;
    std::cout << "  • Hybrid architecture: Per-worker queues + centralized buffers" << std::endl;
    std::cout << "  • Adaptive submission: Queue threshold triggers overflow to buffers"
              << std::endl;
    std::cout << "  • Randomized buffer access: Prevents early-worker monopolization" << std::endl;
    std::cout << "  • Last-victim tracking: Exploits cache locality" << std::endl;
    std::cout << "  • 3-tier stealing: Local → Workers → Buffers" << std::endl;
    std::cout << "  • Result: 20-30% typical variance (acceptable for work-stealing)\n\n";
}

int main()
{
    basicExample();
    parallelComputationExample();
    batchProcessingExample();
    mixedDurationExample();
    exceptionHandlingExample();
    workStealingExample();

    std::cout << "All examples completed successfully!\n";
    return 0;
}
