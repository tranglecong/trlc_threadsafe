#include <chrono>
#include <iostream>
#include <queue>
#include <thread>
#include <vector>

#include "trlc/threadsafe/sync/event.hpp"

using namespace trlc::threadsafe::sync;
using namespace std::chrono_literals;

// Example 1: Auto-reset event for work queue
void example_auto_reset_work_queue()
{
    std::cout << "=== Example 1: Auto-Reset Event (Work Queue) ===\n";

    Event<EventMode::Auto> work_available;
    std::queue<int> work_queue;
    bool done = false;

    // Worker thread processes items one at a time
    std::thread worker([&] {
        while (true) {
            work_available.wait();

            if (done && work_queue.empty()) {
                break;
            }

            if (!work_queue.empty()) {
                int item = work_queue.front();
                work_queue.pop();
                std::cout << "Worker: Processing item " << item << "\n";
                std::this_thread::sleep_for(100ms);
            }
        }
    });

    // Add work items
    for (int i = 1; i <= 5; ++i) {
        work_queue.push(i);
        std::cout << "Main: Added item " << i << "\n";
        work_available.set();  // Auto-resets after waking worker
        std::this_thread::sleep_for(50ms);
    }

    done = true;
    work_available.set();
    worker.join();
    std::cout << "\n";
}

// Example 2: Manual-reset event for shutdown signal
void example_manual_reset_shutdown()
{
    std::cout << "=== Example 2: Manual-Reset Event (Shutdown Signal) ===\n";

    Event<EventMode::Manual> shutdown_event;
    constexpr int kWorkers = 4;

    std::vector<std::thread> workers;
    for (int i = 0; i < kWorkers; ++i) {
        workers.emplace_back([&, id = i] {
            std::cout << "Worker " << id << ": Started\n";

            // Work loop with periodic shutdown check
            for (int j = 0; j < 10; ++j) {
                if (shutdown_event.waitFor(200ms)) {
                    std::cout << "Worker " << id << ": Received shutdown signal\n";
                    break;
                }
                std::cout << "Worker " << id << ": Working... (" << j << "/10)\n";
            }

            std::cout << "Worker " << id << ": Exiting\n";
        });
    }

    std::this_thread::sleep_for(1s);
    std::cout << "\nMain: Sending shutdown signal...\n";
    shutdown_event.set();  // Wakes all workers (manual reset)

    for (auto& t : workers) {
        t.join();
    }
    std::cout << "\n";
}

// Example 3: Manual-reset event set/reset cycles
void example_manual_reset_cycles()
{
    std::cout << "=== Example 3: Manual-Reset Set/Reset Cycles ===\n";

    Event<EventMode::Manual> gate;
    std::atomic<int> passed{0};

    // 3 threads waiting at the gate
    std::vector<std::thread> threads;
    for (int i = 0; i < 3; ++i) {
        threads.emplace_back([&, id = i] {
            for (int cycle = 0; cycle < 3; ++cycle) {
                std::cout << "Thread " << id << ": Waiting at gate (cycle " << cycle << ")\n";
                gate.wait();
                std::cout << "Thread " << id << ": Passed gate!\n";
                passed.fetch_add(1);
                std::this_thread::sleep_for(100ms);
            }
        });
    }

    // Open and close the gate 3 times
    for (int cycle = 0; cycle < 3; ++cycle) {
        std::this_thread::sleep_for(300ms);
        std::cout << "\nMain: Opening gate (cycle " << cycle << ")...\n";
        gate.set();

        std::this_thread::sleep_for(200ms);
        std::cout << "Main: Closing gate...\n";
        gate.reset();
    }

    for (auto& t : threads) {
        t.join();
    }

    std::cout << "Total threads passed: " << passed.load() << "\n\n";
}

// Example 4: Auto vs Manual comparison
void example_auto_vs_manual()
{
    std::cout << "=== Example 4: Auto vs Manual Comparison ===\n";

    // Auto-reset: Only one waiter wakes per set()
    {
        std::cout << "Auto-reset mode:\n";
        Event<EventMode::Auto> auto_event;
        std::atomic<int> woken{0};

        std::vector<std::thread> waiters;
        for (int i = 0; i < 3; ++i) {
            waiters.emplace_back([&, id = i] {
                auto_event.wait();
                woken.fetch_add(1);
                std::cout << "  Waiter " << id << " woke up\n";
            });
        }

        std::this_thread::sleep_for(100ms);
        std::cout << "  Calling set() once...\n";
        auto_event.set();  // Only wakes ONE waiter

        std::this_thread::sleep_for(100ms);
        std::cout << "  Woken: " << woken.load() << "/3 (expected 1)\n";

        // Wake remaining waiters
        auto_event.set();
        auto_event.set();

        for (auto& t : waiters) {
            t.join();
        }
    }

    std::cout << "\n";

    // Manual-reset: All waiters wake on set()
    {
        std::cout << "Manual-reset mode:\n";
        Event<EventMode::Manual> manual_event;
        std::atomic<int> woken{0};

        std::vector<std::thread> waiters;
        for (int i = 0; i < 3; ++i) {
            waiters.emplace_back([&, id = i] {
                manual_event.wait();
                woken.fetch_add(1);
                std::cout << "  Waiter " << id << " woke up\n";
            });
        }

        std::this_thread::sleep_for(100ms);
        std::cout << "  Calling set() once...\n";
        manual_event.set();  // Wakes ALL waiters

        for (auto& t : waiters) {
            t.join();
        }

        std::cout << "  Woken: " << woken.load() << "/3 (expected 3)\n";
    }

    std::cout << "\n";
}

// Example 5: Event with timeout (connection retry)
void example_timeout_retry()
{
    std::cout << "=== Example 5: Timeout with Retry (Connection) ===\n";

    Event<EventMode::Auto> connected;

    std::thread server([&] {
        // Simulate connection delay
        std::this_thread::sleep_for(1500ms);
        std::cout << "Server: Connection established\n";
        connected.set();
    });

    // Client with retry logic
    constexpr int kMaxRetries = 3;
    constexpr auto kTimeout = 700ms;

    for (int attempt = 1; attempt <= kMaxRetries; ++attempt) {
        std::cout << "Client: Connection attempt " << attempt << "/" << kMaxRetries << "...\n";

        if (connected.waitFor(kTimeout)) {
            std::cout << "Client: Connected successfully!\n";
            break;
        } else {
            std::cout << "Client: Timeout, retrying...\n";
        }
    }

    server.join();
    std::cout << "\n";
}

int main()
{
    std::cout << "TRLC-ThreadSafe Event Examples\n";
    std::cout << "===============================\n\n";

    example_auto_reset_work_queue();
    example_manual_reset_shutdown();
    example_manual_reset_cycles();
    example_auto_vs_manual();
    example_timeout_retry();

    std::cout << "All examples completed!\n";
    return 0;
}
