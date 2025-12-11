#include <chrono>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include "trlc/threadsafe/sync/notification.hpp"

using namespace trlc::threadsafe::sync;
using namespace std::chrono_literals;

// Example 1: Simple worker completion signaling
void example_worker_completion()
{
    std::cout << "=== Example 1: Worker Completion Signaling ===\n";

    Notification task_complete;
    std::string result;

    // Start worker thread
    std::thread worker([&] {
        std::cout << "Worker: Processing task...\n";
        std::this_thread::sleep_for(500ms);
        result = "Task completed successfully!";
        task_complete.notify();
        std::cout << "Worker: Notified completion\n";
    });

    // Main thread waits for completion
    std::cout << "Main: Waiting for worker to complete...\n";
    task_complete.wait();
    std::cout << "Main: Worker done! Result: " << result << "\n";

    worker.join();
    std::cout << "\n";
}

// Example 2: Timeout with fallback
void example_timeout_fallback()
{
    std::cout << "=== Example 2: Timeout with Fallback ===\n";

    Notification response_ready;
    bool use_cache = false;

    // Simulate slow network request
    std::thread network_thread([&] {
        std::this_thread::sleep_for(2s);  // Simulates slow network
        response_ready.notify();
    });

    std::cout << "Waiting for network response (timeout: 1s)...\n";
    if (response_ready.waitFor(1s)) {
        std::cout << "Got network response!\n";
    } else {
        std::cout << "Timeout! Using cached data instead.\n";
        use_cache = true;
    }

    network_thread.join();

    if (use_cache) {
        std::cout << "Serving data from cache\n";
    }
    std::cout << "\n";
}

// Example 3: Multiple waiters with notifyAll()
void example_multiple_waiters()
{
    std::cout << "=== Example 3: Multiple Waiters (Barrier Pattern) ===\n";

    Notification start_signal;
    constexpr int kThreads = 5;

    std::vector<std::thread> threads;
    for (int i = 0; i < kThreads; ++i) {
        threads.emplace_back([&, id = i] {
            std::cout << "Thread " << id << ": Waiting for start signal...\n";
            start_signal.wait();
            std::cout << "Thread " << id << ": Started!\n";
        });
    }

    std::this_thread::sleep_for(500ms);
    std::cout << "\nMain: Sending start signal to all threads...\n";
    start_signal.notifyAll();

    for (auto& t : threads) {
        t.join();
    }
    std::cout << "\n";
}

// Example 4: Check status without blocking
void example_non_blocking_check()
{
    std::cout << "=== Example 4: Non-blocking Status Check ===\n";

    Notification data_ready;

    std::thread processor([&] {
        std::this_thread::sleep_for(300ms);
        data_ready.notify();
    });

    // Periodically check status without blocking
    for (int i = 0; i < 5; ++i) {
        if (data_ready.isNotified()) {
            std::cout << "Data is ready!\n";
            break;
        }
        std::cout << "Check " << (i + 1) << ": Data not ready yet, doing other work...\n";
        std::this_thread::sleep_for(100ms);
    }

    processor.join();
    std::cout << "\n";
}

// Example 5: Pipeline stage completion
void example_pipeline()
{
    std::cout << "=== Example 5: Pipeline Stage Completion ===\n";

    Notification stage1_done;
    Notification stage2_done;
    Notification stage3_done;

    int data = 0;

    // Stage 1: Load data
    std::thread stage1([&] {
        std::cout << "Stage 1: Loading data...\n";
        std::this_thread::sleep_for(200ms);
        data = 42;
        std::cout << "Stage 1: Done (data = " << data << ")\n";
        stage1_done.notify();
    });

    // Stage 2: Process data
    std::thread stage2([&] {
        stage1_done.wait();
        std::cout << "Stage 2: Processing data...\n";
        std::this_thread::sleep_for(200ms);
        data *= 2;
        std::cout << "Stage 2: Done (data = " << data << ")\n";
        stage2_done.notify();
    });

    // Stage 3: Save result
    std::thread stage3([&] {
        stage2_done.wait();
        std::cout << "Stage 3: Saving result...\n";
        std::this_thread::sleep_for(200ms);
        std::cout << "Stage 3: Done (final result = " << data << ")\n";
        stage3_done.notify();
    });

    // Wait for pipeline to complete
    stage3_done.wait();
    std::cout << "Pipeline complete!\n";

    stage1.join();
    stage2.join();
    stage3.join();
    std::cout << "\n";
}

int main()
{
    std::cout << "TRLC-ThreadSafe Notification Examples\n";
    std::cout << "======================================\n\n";

    example_worker_completion();
    example_timeout_fallback();
    example_multiple_waiters();
    example_non_blocking_check();
    example_pipeline();

    std::cout << "All examples completed!\n";
    return 0;
}
