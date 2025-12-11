// SPDX-License-Identifier: MIT
// Copyright (c) 2025 Trang Le

/**
 * @file channel_example.cpp
 * @brief Comprehensive examples of Channel usage patterns
 *
 * Demonstrates:
 * - Unbuffered (rendezvous) channels
 * - Bounded buffered channels
 * - Unbounded buffered channels
 * - Producer-consumer patterns
 * - Worker pools with select()
 * - Pipeline patterns
 * - Fan-out and fan-in patterns
 * - Graceful shutdown
 */

#include <trlc/threadsafe/containers/channel.hpp>

#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>
#include <vector>

using namespace trlc::threadsafe;
using namespace trlc::threadsafe::containers;
using namespace std::chrono_literals;

// ============================================================================
// Example 1: Unbuffered Channel - Rendezvous Synchronization
// ============================================================================

void example_unbuffered_rendezvous()
{
    std::cout << "\n=== Example 1: Unbuffered Rendezvous ===" << std::endl;

    Channel<std::string, Unbuffered> chan;

    std::thread server([&] {
        std::cout << "Server: Waiting for request..." << std::endl;
        auto result = chan.recv();
        if (result.isOk()) {
            std::cout << "Server: Received request: " << result.value() << std::endl;
            std::cout << "Server: Processing..." << std::endl;
            std::this_thread::sleep_for(100ms);
            std::cout << "Server: Done processing" << std::endl;
        }
    });

    std::thread client([&] {
        std::this_thread::sleep_for(50ms);
        std::cout << "Client: Sending request..." << std::endl;
        auto result = chan.send("Hello, Server!");
        if (result.isOk()) {
            std::cout << "Client: Request delivered (rendezvous complete)" << std::endl;
        }
    });

    server.join();
    client.join();
}

// ============================================================================
// Example 2: Bounded Channel - Producer-Consumer with Backpressure
// ============================================================================

void example_bounded_backpressure()
{
    std::cout << "\n=== Example 2: Bounded Backpressure Control ===" << std::endl;

    Channel<int, Bounded<4>> chan;  // Buffer size: 4
    std::atomic<int> produced{0};
    std::atomic<int> consumed{0};

    // Fast producer (will be throttled by buffer size)
    std::thread producer([&] {
        for (int i = 0; i < 10; ++i) {
            std::cout << "Producer: Sending " << i << "..." << std::endl;
            chan.send(i);  // Blocks when buffer full
            produced++;
            std::cout << "Producer: Sent " << i << " (produced: " << produced.load() << ")"
                      << std::endl;
        }
        chan.close();
    });

    // Slow consumer (creates backpressure)
    std::thread consumer([&] {
        while (true) {
            std::this_thread::sleep_for(50ms);  // Slow processing
            auto result = chan.recv();
            if (result.isErr() && result.error() == ChannelStatus::channelClosed) {
                break;
            }
            if (result.isOk()) {
                consumed++;
                std::cout << "Consumer: Received " << result.value()
                          << " (consumed: " << consumed.load() << ")" << std::endl;
            }
        }
    });

    producer.join();
    consumer.join();

    std::cout << "Total produced: " << produced.load() << ", consumed: " << consumed.load()
              << std::endl;
}

// ============================================================================
// Example 3: Unbounded Channel - High Throughput Logging
// ============================================================================

struct LogEntry {
    std::string level;
    std::string message;
    std::chrono::system_clock::time_point timestamp;
};

void example_unbounded_logging()
{
    std::cout << "\n=== Example 3: Unbounded Logging System ===" << std::endl;

    Channel<LogEntry, Unbounded> log_chan;

    // Logger thread (never blocks producers)
    std::thread logger([&] {
        int count = 0;
        while (true) {
            auto result = log_chan.recv();
            if (result.isErr() && result.error() == ChannelStatus::channelClosed) {
                break;
            }
            if (result.isOk()) {
                const auto& entry = result.value();
                std::cout << "[" << entry.level << "] " << entry.message << std::endl;
                count++;
            }
        }
        std::cout << "Logger: Processed " << count << " log entries" << std::endl;
    });

    // Multiple producers logging concurrently
    std::vector<std::thread> producers;
    for (int i = 0; i < 3; ++i) {
        producers.emplace_back([&, i] {
            for (int j = 0; j < 5; ++j) {
                log_chan.send(LogEntry{
                    "INFO", "Producer " + std::to_string(i) + " message " + std::to_string(j),
                    std::chrono::system_clock::now()});
                std::this_thread::sleep_for(10ms);  // Faster logging
            }
        });
    }

    for (auto& t : producers)
        t.join();
    log_chan.close();
    logger.join();
}

// ============================================================================
// Example 4: Worker Pool with select()
// ============================================================================

struct Task {
    int id;
    std::string data;
};

void example_worker_pool()
{
    std::cout << "\n=== Example 4: Worker Pool Pattern ===" << std::endl;

    Channel<Task, Bounded<8>> task_chan;
    Channel<int, Bounded<8>> result_chan;

    // Worker threads
    constexpr int num_workers = 3;
    std::vector<std::thread> workers;

    for (int w = 0; w < num_workers; ++w) {
        workers.emplace_back([&, w] {
            while (true) {
                // Try to receive a task
                auto task_result = task_chan.recv();

                if (task_result.isOk()) {
                    // Got a task - process it
                    const auto& task = task_result.value();
                    std::cout << "Worker " << w << ": Processing task " << task.id << std::endl;
                    std::this_thread::sleep_for(50ms);  // Simulate work
                    result_chan.send(task.id);
                } else if (task_result.error() == ChannelStatus::channelClosed) {
                    // Task channel closed - exit
                    std::cout << "Worker " << w << ": Task channel closed, exiting" << std::endl;
                    break;
                }
            }
        });
    }

    // Task producer
    std::thread producer([&] {
        for (int i = 0; i < 10; ++i) {
            task_chan.send(Task{i, "data_" + std::to_string(i)});
            std::this_thread::sleep_for(30ms);
        }
        task_chan.close();
        std::cout << "Producer: Task channel closed" << std::endl;
    });

    // Result collector
    std::thread collector([&] {
        int count = 0;
        while (true) {
            auto result = result_chan.recvFor(2s);
            if (result.isErr()) {
                if (result.error() == ChannelStatus::channelClosed) {
                    break;
                } else if (result.error() == ChannelStatus::timeout) {
                    std::cout << "Collector: Timeout, assuming done" << std::endl;
                    break;
                }
            }
            if (result.isOk()) {
                count++;
                std::cout << "Collector: Received result for task " << result.value() << std::endl;
            }
        }
        std::cout << "Collector: Total results: " << count << std::endl;
    });

    producer.join();

    // Wait for workers to finish processing all tasks
    for (auto& w : workers) {
        w.join();
    }

    result_chan.close();
    collector.join();
}

// ============================================================================
// Example 5: Pipeline Pattern
// ============================================================================

void example_pipeline()
{
    std::cout << "\n=== Example 5: Pipeline Processing ===" << std::endl;

    Channel<int, Bounded<4>> stage1_out;
    Channel<int, Bounded<4>> stage2_out;
    Channel<int, Bounded<4>> stage3_out;

    // Stage 1: Generate numbers
    std::thread stage1([&] {
        std::cout << "Stage 1: Generating numbers..." << std::endl;
        for (int i = 1; i <= 10; ++i) {
            stage1_out.send(i);
            std::this_thread::sleep_for(20ms);
        }
        stage1_out.close();
    });

    // Stage 2: Square numbers
    std::thread stage2([&] {
        std::cout << "Stage 2: Squaring numbers..." << std::endl;
        while (true) {
            auto result = stage1_out.recv();
            if (result.isErr() && result.error() == ChannelStatus::channelClosed) {
                break;
            }
            if (result.isOk()) {
                int squared = result.value() * result.value();
                stage2_out.send(squared);
            }
        }
        stage2_out.close();
    });

    // Stage 3: Add 100
    std::thread stage3([&] {
        std::cout << "Stage 3: Adding 100..." << std::endl;
        while (true) {
            auto result = stage2_out.recv();
            if (result.isErr() && result.error() == ChannelStatus::channelClosed) {
                break;
            }
            if (result.isOk()) {
                int final = result.value() + 100;
                stage3_out.send(final);
            }
        }
        stage3_out.close();
    });

    // Final consumer
    std::thread consumer([&] {
        std::cout << "Consumer: Receiving final results..." << std::endl;
        while (true) {
            auto result = stage3_out.recv();
            if (result.isErr() && result.error() == ChannelStatus::channelClosed) {
                break;
            }
            if (result.isOk()) {
                std::cout << "Final result: " << result.value() << std::endl;
            }
        }
    });

    stage1.join();
    stage2.join();
    stage3.join();
    consumer.join();
}

// ============================================================================
// Example 6: Fan-Out and Fan-In Pattern
// ============================================================================

void example_fan_out_fan_in()
{
    std::cout << "\n=== Example 6: Fan-Out / Fan-In Pattern ===" << std::endl;

    Channel<int, Bounded<8>> input_chan;
    Channel<int, Bounded<16>> output_chan;

    // Producer
    std::thread producer([&] {
        std::cout << "Producer: Sending work items..." << std::endl;
        for (int i = 0; i < 20; ++i) {
            input_chan.send(i);
        }
        input_chan.close();
    });

    // Fan-out: Multiple workers process in parallel
    constexpr int num_workers = 4;
    std::vector<std::thread> workers;

    for (int w = 0; w < num_workers; ++w) {
        workers.emplace_back([&, w] {
            while (true) {
                auto result = input_chan.recv();
                if (result.isErr() && result.error() == ChannelStatus::channelClosed) {
                    break;
                }
                if (result.isOk()) {
                    int value = result.value();
                    std::cout << "Worker " << w << ": Processing " << value << std::endl;
                    std::this_thread::sleep_for(50ms);  // Simulate work
                    output_chan.send(value * 2);        // Fan-in to output channel
                }
            }
        });
    }

    // Collector (fan-in)
    std::thread collector([&] {
        std::this_thread::sleep_for(100ms);  // Let workers start

        int count = 0;
        int sum = 0;
        while (true) {
            auto result = output_chan.recvFor(2s);
            if (result.isErr()) {
                if (result.error() == ChannelStatus::timeout) {
                    std::cout << "Collector: Timeout (assuming all done)" << std::endl;
                    break;
                } else if (result.error() == ChannelStatus::channelClosed) {
                    std::cout << "Collector: Channel closed" << std::endl;
                    break;
                }
            }
            if (result.isOk()) {
                count++;
                sum += result.value();
            }
        }
        std::cout << "Collector: Received " << count << " results, sum: " << sum << std::endl;
    });

    producer.join();
    for (auto& w : workers)
        w.join();
    output_chan.close();
    collector.join();
}

// ============================================================================
// Example 7: Timeout Patterns
// ============================================================================

void example_timeouts()
{
    std::cout << "\n=== Example 7: Timeout Patterns ===" << std::endl;

    Channel<std::string, Bounded<4>> chan;

    // Send with timeout
    std::thread sender([&] {
        for (int i = 0; i < 5; ++i) {
            std::string msg = "Message " + std::to_string(i);
            auto result = chan.sendFor(msg, 500ms);

            if (result.isOk()) {
                std::cout << "Sender: Sent " << msg << std::endl;
            } else if (result.error() == ChannelStatus::timeout) {
                std::cout << "Sender: Timeout sending " << msg << std::endl;
            }

            std::this_thread::sleep_for(100ms);
        }
        chan.close();
    });

    // Receive with timeout
    std::thread receiver([&] {
        while (true) {
            auto result = chan.recvFor(1s);

            if (result.isOk()) {
                std::cout << "Receiver: Received " << result.value() << std::endl;
                std::this_thread::sleep_for(200ms);  // Process slowly
            } else if (result.error() == ChannelStatus::timeout) {
                std::cout << "Receiver: Timeout waiting for data" << std::endl;
            } else if (result.error() == ChannelStatus::channelClosed) {
                std::cout << "Receiver: Channel closed" << std::endl;
                break;
            }
        }
    });

    sender.join();
    receiver.join();
}

// ============================================================================
// Main: Run All Examples
// ============================================================================

int main()
{
    std::cout << "╔══════════════════════════════════════════════════╗" << std::endl;
    std::cout << "║  Channel Examples - TRLC-ThreadSafe v2.0        ║" << std::endl;
    std::cout << "╚══════════════════════════════════════════════════╝" << std::endl;

    example_unbuffered_rendezvous();
    example_bounded_backpressure();
    example_unbounded_logging();
    example_worker_pool();
    example_pipeline();
    example_fan_out_fan_in();
    example_timeouts();

    std::cout << "\n✅ All examples completed successfully!" << std::endl;
    return 0;
}
