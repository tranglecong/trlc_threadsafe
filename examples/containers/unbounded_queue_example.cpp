// SPDX-License-Identifier: MIT
// Copyright (c) 2025 Trang Le

/**
 * @file unbounded_queue_example.cpp
 * @brief Practical examples demonstrating UnboundedQueue usage patterns
 */

#include <trlc/threadsafe/containers/unbounded_queue.hpp>

#include <chrono>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace trlc::threadsafe::containers;
using namespace trlc::threadsafe::core;
using trlc::threadsafe::StatusCode;
using namespace std::chrono_literals;

// ============================================================================
// Example 1: Basic Producer-Consumer Pattern
// ============================================================================

void basic_producer_consumer()
{
    std::cout << "=== Example 1: Basic Producer-Consumer ===\n";

    UnboundedQueue<int> queue;
    constexpr int num_items = 20;

    // Producer thread
    std::thread producer([&] {
        std::cout << "Producer: Starting to produce " << num_items << " items\n";
        for (int i = 0; i < num_items; ++i) {
            queue.push(i);
            std::cout << "Produced: " << i << " (queue size: " << queue.size() << ")\n";
            std::this_thread::sleep_for(10ms);
        }
        std::cout << "Producer: Finished\n";
    });

    // Consumer thread (slower than producer)
    std::thread consumer([&] {
        std::cout << "Consumer: Starting to consume\n";
        for (int i = 0; i < num_items; ++i) {
            auto result = queue.pop();
            if (result.isOk()) {
                std::cout << "Consumed: " << result.value() << " (queue size: " << queue.size()
                          << ")\n";
                std::this_thread::sleep_for(15ms);
            }
        }
        std::cout << "Consumer: Finished\n";
    });

    producer.join();
    consumer.join();

    std::cout << "Final queue size: " << queue.size() << "\n";
    std::cout << "\n";
}

// ============================================================================
// Example 2: Logging Queue (Unbounded Buffering)
// ============================================================================

void logging_queue()
{
    std::cout << "=== Example 2: Logging Queue ===\n";

    struct LogEntry {
        std::string level;
        std::string message;
    };

    UnboundedQueue<LogEntry> log_queue;
    std::atomic<bool> done{false};

    // Logger thread (processes logs from queue)
    std::thread logger([&] {
        std::cout << "Logger: Started\n";
        while (true) {
            auto result = log_queue.tryPop();
            if (result.isOk()) {
                auto& entry = result.value();
                std::cout << "[" << entry.level << "] " << entry.message << "\n";
            } else if (done && log_queue.empty()) {
                break;
            } else {
                std::this_thread::sleep_for(5ms);
            }
        }
        std::cout << "Logger: Finished\n";
    });

    // Application threads logging messages
    auto log = [&](const std::string& level, const std::string& msg) {
        log_queue.push(LogEntry{level, msg});
    };

    log("INFO", "Application started");
    log("DEBUG", "Connecting to database...");
    std::this_thread::sleep_for(10ms);
    log("INFO", "Database connected");
    log("WARN", "Cache miss detected");
    log("ERROR", "Failed to load config");
    log("INFO", "Retrying...");
    log("INFO", "Application running normally");

    done = true;
    logger.join();

    std::cout << "\n";
}

// ============================================================================
// Example 3: Task Distribution (Thread Pool Pattern)
// ============================================================================

void task_distribution()
{
    std::cout << "=== Example 3: Task Distribution ===\n";

    struct Task {
        int id;
        std::string name;
        int workload_ms;
    };

    UnboundedQueue<Task> task_queue;
    std::atomic<bool> shutdown{false};
    std::atomic<int> completed{0};

    // Worker threads (simulates thread pool)
    constexpr int num_workers = 3;
    std::vector<std::thread> workers;
    workers.reserve(num_workers);

    for (int i = 0; i < num_workers; ++i) {
        workers.emplace_back([&, worker_id = i] {
            std::cout << "Worker " << worker_id << ": Started\n";
            while (true) {
                auto result = task_queue.tryPop();
                if (result.isOk()) {
                    auto& task = result.value();
                    std::cout << "Worker " << worker_id << ": Processing task " << task.id << " ("
                              << task.name << ")\n";
                    std::this_thread::sleep_for(std::chrono::milliseconds(task.workload_ms));
                    completed++;
                } else if (shutdown && task_queue.empty()) {
                    break;
                } else {
                    std::this_thread::sleep_for(5ms);
                }
            }
            std::cout << "Worker " << worker_id << ": Finished\n";
        });
    }

    // Main thread submits tasks
    std::vector<Task> tasks = {
        {1, "Parse config", 50},      {2, "Load data", 30},       {3, "Process batch 1", 40},
        {4, "Process batch 2", 35},   {5, "Process batch 3", 45}, {6, "Generate report", 60},
        {7, "Send notification", 20}, {8, "Cleanup", 25},
    };

    std::cout << "Submitting " << tasks.size() << " tasks...\n";
    for (auto& task : tasks) {
        task_queue.push(task);
    }

    // Wait for completion
    while (completed < static_cast<int>(tasks.size())) {
        std::this_thread::sleep_for(10ms);
    }

    shutdown = true;

    for (auto& worker : workers) {
        worker.join();
    }

    std::cout << "All tasks completed!\n";
    std::cout << "\n";
}

// ============================================================================
// Example 4: Event Bus (Multiple Subscribers)
// ============================================================================

void event_bus()
{
    std::cout << "=== Example 4: Event Bus ===\n";

    struct Event {
        std::string type;
        std::string data;
    };

    UnboundedQueue<Event> event_queue;
    std::atomic<bool> stop{false};

    // Subscriber 1: Analytics
    std::thread analytics([&] {
        int events_processed = 0;
        while (!stop || !event_queue.empty()) {
            auto result = event_queue.tryPop();
            if (result.isOk()) {
                auto& event = result.value();
                if (event.type == "user_action") {
                    std::cout << "[Analytics] Tracking: " << event.data << "\n";
                    events_processed++;
                }
            } else {
                std::this_thread::yield();
            }
        }
        std::cout << "[Analytics] Processed " << events_processed << " events\n";
    });

    // Subscriber 2: Logging
    std::thread logging([&] {
        int events_logged = 0;
        while (!stop || !event_queue.empty()) {
            auto result = event_queue.tryPop();
            if (result.isOk()) {
                auto& event = result.value();
                std::cout << "[Logger] " << event.type << ": " << event.data << "\n";
                events_logged++;
            } else {
                std::this_thread::yield();
            }
        }
        std::cout << "[Logger] Logged " << events_logged << " events\n";
    });

    // Publisher: Generate events
    std::vector<Event> events = {
        {"user_action", "Button clicked"}, {"system", "Cache cleared"},
        {"user_action", "Page viewed"},    {"error", "Connection lost"},
        {"user_action", "Form submitted"}, {"system", "Backup completed"},
    };

    std::cout << "Publishing events...\n";
    for (auto& event : events) {
        event_queue.push(event);
        std::this_thread::sleep_for(15ms);
    }

    stop = true;
    analytics.join();
    logging.join();

    std::cout << "\n";
}

// ============================================================================
// Example 5: Timeout Handling
// ============================================================================

void timeout_handling()
{
    std::cout << "=== Example 5: Timeout Handling ===\n";

    UnboundedQueue<std::string> queue;

    // Try to pop with timeout (will timeout since queue is empty)
    std::cout << "Attempting to pop with 50ms timeout...\n";
    auto start = std::chrono::steady_clock::now();
    auto result = queue.popFor(50ms);
    auto elapsed = std::chrono::steady_clock::now() - start;

    if (result.isErr() && result.error() == StatusCode::deadline_exceeded) {
        std::cout << "Timeout occurred after "
                  << std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count()
                  << "ms\n";
    }

    // Producer arrives late
    std::thread late_producer([&] {
        std::this_thread::sleep_for(30ms);
        queue.push("Late arrival");
    });

    // Try again with longer timeout
    std::cout << "Attempting to pop with 100ms timeout...\n";
    start = std::chrono::steady_clock::now();
    result = queue.popFor(100ms);
    elapsed = std::chrono::steady_clock::now() - start;

    if (result.isOk()) {
        std::cout << "Success after "
                  << std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count()
                  << "ms: " << result.value() << "\n";
    }

    late_producer.join();
    std::cout << "\n";
}

// ============================================================================
// Example 6: High Throughput Scenario
// ============================================================================

void high_throughput()
{
    std::cout << "=== Example 6: High Throughput ===\n";

    UnboundedQueue<int> queue;
    constexpr int num_items = 100000;
    std::atomic<int> consumed{0};

    auto start = std::chrono::steady_clock::now();

    // Producer: Fast batch push
    std::thread producer([&] {
        for (int i = 0; i < num_items; ++i) {
            queue.push(i);
        }
    });

    // Consumer: Fast batch pop
    std::thread consumer([&] {
        while (consumed < num_items) {
            auto result = queue.tryPop();
            if (result.isOk()) {
                consumed++;
            }
        }
    });

    producer.join();
    consumer.join();

    auto elapsed = std::chrono::steady_clock::now() - start;
    auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count();
    auto throughput = (static_cast<long>(num_items) * 1000) / (elapsed_ms > 0 ? elapsed_ms : 1);

    std::cout << "Processed " << num_items << " items in " << elapsed_ms << "ms\n";
    std::cout << "Throughput: " << throughput << " ops/s\n";
    std::cout << "\n";
}

// ============================================================================
// Main
// ============================================================================

int main()
{
    std::cout << "UnboundedQueue Examples\n";
    std::cout << "======================\n\n";

    basic_producer_consumer();
    logging_queue();
    task_distribution();
    event_bus();
    timeout_handling();
    high_throughput();

    std::cout << "All examples completed!\n";
    return 0;
}
