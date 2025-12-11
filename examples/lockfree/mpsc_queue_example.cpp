// TRLC-ThreadSafe v2.0 - MPSCQueue Examples
// Copyright (c) 2025 trlc
// SPDX-License-Identifier: MIT

#include <trlc/threadsafe/lockfree/mpsc_queue.hpp>

#include <chrono>
#include <iomanip>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace trlc::threadsafe::lockfree;
using namespace std::chrono;

// ============================================================================
// Example 1: Multi-threaded Logging System
// ============================================================================

struct LogEntry {
    int thread_id;
    steady_clock::time_point timestamp;
    std::string message;

    LogEntry(int tid, std::string msg)
        : thread_id(tid), timestamp(steady_clock::now()), message(std::move(msg))
    {
    }
};

void example1_logging_system()
{
    std::cout << "\n=== Example 1: Multi-threaded Logging System ===\n";

    MPSCQueue<LogEntry> log_queue;
    constexpr int num_threads = 4;
    constexpr int logs_per_thread = 250;

    auto start = steady_clock::now();

    // Multiple producer threads (application threads)
    std::vector<std::thread> producers;
    for (int i = 0; i < num_threads; ++i) {
        producers.emplace_back([&, i] {
            for (int j = 0; j < logs_per_thread; ++j) {
                log_queue.push(LogEntry{i, "Log message " + std::to_string(j) + " from thread " +
                                               std::to_string(i)});

                // Simulate work
                std::this_thread::sleep_for(microseconds(10));
            }
        });
    }

    // Single consumer thread (logger thread)
    std::atomic<bool> done{false};
    int processed = 0;

    std::thread consumer([&] {
        std::vector<LogEntry> batch;

        while (!done.load(std::memory_order_acquire) || !log_queue.empty()) {
            // Bulk dequeue for efficiency
            batch.clear();
            log_queue.tryPopBulk(std::back_inserter(batch), 50);

            // Process batch (write to disk, etc.)
            processed += batch.size();
        }
    });

    // Wait for producers to finish
    for (auto& t : producers) {
        t.join();
    }

    done.store(true, std::memory_order_release);
    consumer.join();

    auto end = steady_clock::now();
    auto duration = duration_cast<milliseconds>(end - start);

    std::cout << "Processed " << processed << " log entries\n";
    std::cout << "Duration: " << duration.count() << "ms\n";
    std::cout << "Throughput: " << (processed * 1000.0 / duration.count()) << " logs/sec\n";
}

// ============================================================================
// Example 2: Event Aggregation System
// ============================================================================

struct Event {
    int source_id;
    int event_type;
    long long value;
    steady_clock::time_point timestamp;

    Event(int src, int type, long long val)
        : source_id(src), event_type(type), value(val), timestamp(steady_clock::now())
    {
    }
};

void example2_event_aggregation()
{
    std::cout << "\n=== Example 2: Event Aggregation System ===\n";

    MPSCQueue<Event> event_queue;
    constexpr int num_sources = 8;
    constexpr int events_per_source = 500;

    auto start = steady_clock::now();

    // Multiple event sources (sensors, monitors, etc.)
    std::vector<std::thread> sources;
    for (int i = 0; i < num_sources; ++i) {
        sources.emplace_back([&, i] {
            for (int j = 0; j < events_per_source; ++j) {
                event_queue.push(Event{i, j % 5, j * 100});

                // Simulate event rate (high frequency)
                if (j % 10 == 0) {
                    std::this_thread::sleep_for(microseconds(1));
                }
            }
        });
    }

    // Single aggregator thread
    std::atomic<bool> done{false};
    std::vector<long long> per_source_sum(num_sources, 0);
    std::vector<int> per_source_count(num_sources, 0);

    std::thread aggregator([&] {
        while (!done.load(std::memory_order_acquire) || !event_queue.empty()) {
            auto event = event_queue.tryPop();
            if (event) {
                per_source_sum[event.value().source_id] += event.value().value;
                per_source_count[event.value().source_id]++;
            }
        }
    });

    // Wait for sources
    for (auto& t : sources) {
        t.join();
    }

    done.store(true, std::memory_order_release);
    aggregator.join();

    auto end = steady_clock::now();
    auto duration = duration_cast<milliseconds>(end - start);

    std::cout << "Aggregated " << (num_sources * events_per_source) << " events\n";
    std::cout << "Duration: " << duration.count() << "ms\n";
    std::cout << "Event rate: " << ((num_sources * events_per_source * 1000.0) / duration.count())
              << " events/sec\n";

    std::cout << "\nPer-source statistics:\n";
    for (int i = 0; i < num_sources; ++i) {
        std::cout << "  Source " << i << ": " << per_source_count[i]
                  << " events, sum = " << per_source_sum[i] << "\n";
    }
}

// ============================================================================
// Example 3: Command Processing System
// ============================================================================

struct Command {
    int command_id;
    std::string command_type;
    std::vector<std::string> args;

    Command(int id, std::string type, std::vector<std::string> a)
        : command_id(id), command_type(std::move(type)), args(std::move(a))
    {
    }
};

void example3_command_processing()
{
    std::cout << "\n=== Example 3: Command Processing System ===\n";

    MPSCQueue<Command> command_queue;
    constexpr int num_clients = 4;
    constexpr int commands_per_client = 100;

    auto start = steady_clock::now();

    // Multiple client threads submitting commands
    std::vector<std::thread> clients;
    for (int i = 0; i < num_clients; ++i) {
        clients.emplace_back([&, i] {
            for (int j = 0; j < commands_per_client; ++j) {
                std::vector<std::string> args;
                for (int k = 0; k < 3; ++k) {
                    args.push_back("arg" + std::to_string(k));
                }

                command_queue.push(Command{i * commands_per_client + j,
                                           "command_type_" + std::to_string(j % 5),
                                           std::move(args)});

                // Simulate command submission rate
                std::this_thread::sleep_for(microseconds(50));
            }
        });
    }

    // Single command processor
    std::atomic<bool> done{false};
    int processed = 0;
    std::vector<int> commands_by_type(5, 0);

    std::thread processor([&] {
        while (!done.load(std::memory_order_acquire) || !command_queue.empty()) {
            auto cmd = command_queue.tryPop();
            if (cmd) {
                // Extract type number
                int type = (cmd.value().command_id % commands_per_client) % 5;
                commands_by_type[type]++;
                ++processed;

                // Simulate processing time
                std::this_thread::sleep_for(microseconds(10));
            }
        }
    });

    // Wait for clients
    for (auto& t : clients) {
        t.join();
    }

    done.store(true, std::memory_order_release);
    processor.join();

    auto end = steady_clock::now();
    auto duration = duration_cast<milliseconds>(end - start);

    std::cout << "Processed " << processed << " commands\n";
    std::cout << "Duration: " << duration.count() << "ms\n";
    std::cout << "Command rate: " << (processed * 1000.0 / duration.count()) << " commands/sec\n";

    std::cout << "\nCommands by type:\n";
    for (int i = 0; i < 5; ++i) {
        std::cout << "  Type " << i << ": " << commands_by_type[i] << " commands\n";
    }
}

// ============================================================================
// Example 4: Move-Only Types (Message Passing)
// ============================================================================

struct Message {
    std::unique_ptr<std::string> payload;
    int priority;

    Message(std::string data, int prio)
        : payload(std::make_unique<std::string>(std::move(data))), priority(prio)
    {
    }
};

void example4_move_only_messages()
{
    std::cout << "\n=== Example 4: Move-Only Types (Message Passing) ===\n";

    MPSCQueue<Message> message_queue;
    constexpr int num_senders = 4;
    constexpr int messages_per_sender = 50;

    auto start = steady_clock::now();

    // Multiple senders
    std::vector<std::thread> senders;
    for (int i = 0; i < num_senders; ++i) {
        senders.emplace_back([&, i] {
            for (int j = 0; j < messages_per_sender; ++j) {
                std::string data =
                    "Message from sender " + std::to_string(i) + " #" + std::to_string(j);
                int priority = j % 3;  // 0=low, 1=normal, 2=high

                message_queue.push(Message{std::move(data), priority});

                std::this_thread::sleep_for(microseconds(100));
            }
        });
    }

    // Single receiver
    std::atomic<bool> done{false};
    int received = 0;
    std::vector<int> by_priority(3, 0);

    std::thread receiver([&] {
        while (!done.load(std::memory_order_acquire) || !message_queue.empty()) {
            auto msg = message_queue.tryPop();
            if (msg) {
                by_priority[msg.value().priority]++;
                ++received;
            }
        }
    });

    // Wait for senders
    for (auto& t : senders) {
        t.join();
    }

    done.store(true, std::memory_order_release);
    receiver.join();

    auto end = steady_clock::now();
    auto duration = duration_cast<milliseconds>(end - start);

    std::cout << "Received " << received << " messages\n";
    std::cout << "Duration: " << duration.count() << "ms\n";
    std::cout << "Message rate: " << (received * 1000.0 / duration.count()) << " messages/sec\n";

    std::cout << "\nMessages by priority:\n";
    std::cout << "  Low (0): " << by_priority[0] << "\n";
    std::cout << "  Normal (1): " << by_priority[1] << "\n";
    std::cout << "  High (2): " << by_priority[2] << "\n";
}

// ============================================================================
// Example 5: Performance Measurement
// ============================================================================

void example5_performance_measurement()
{
    std::cout << "\n=== Example 5: Performance Measurement ===\n";

    MPSCQueue<int> queue;
    constexpr int iterations = 100000;
    constexpr int num_producers = 4;
    constexpr int items_per_producer = iterations / num_producers;

    // Measure multi-producer throughput
    auto start = steady_clock::now();

    std::vector<std::thread> producers;
    for (int p = 0; p < num_producers; ++p) {
        producers.emplace_back([&, p] {
            int base = p * items_per_producer;
            for (int i = 0; i < items_per_producer; ++i) {
                queue.push(base + i);
            }
        });
    }

    std::thread consumer([&] {
        int count = 0;
        while (count < iterations) {
            if (queue.tryPop()) {
                ++count;
            }
        }
    });

    for (auto& t : producers) {
        t.join();
    }
    consumer.join();

    auto end = steady_clock::now();
    auto total_ns = duration_cast<nanoseconds>(end - start).count();

    double avg_push_ns = static_cast<double>(total_ns) / iterations;
    double throughput = (iterations * 1e9) / total_ns;

    std::cout << "Total operations: " << iterations << "\n";
    std::cout << "Number of producers: " << num_producers << "\n";
    std::cout << "Total time: " << (total_ns / 1e6) << "ms\n";
    std::cout << "Average latency: " << avg_push_ns << "ns per operation\n";
    std::cout << "Throughput: " << std::fixed << std::setprecision(2) << (throughput / 1e6)
              << "M ops/sec\n";

    // Single-threaded baseline
    MPSCQueue<int> single_queue;

    start = steady_clock::now();
    for (int i = 0; i < iterations; ++i) {
        single_queue.push(i);
        (void)single_queue.tryPop();
    }
    end = steady_clock::now();

    auto single_ns = duration_cast<nanoseconds>(end - start).count();
    double single_avg = static_cast<double>(single_ns) / (2 * iterations);

    std::cout << "\nSingle-threaded baseline:\n";
    std::cout << "Average operation: " << single_avg << "ns\n";
    std::cout << "Overhead ratio: " << std::fixed << std::setprecision(2)
              << (avg_push_ns / single_avg) << "x\n";
}

// ============================================================================
// Main
// ============================================================================

int main()
{
    std::cout << "TRLC-ThreadSafe MPSCQueue Examples\n";
    std::cout << "===================================\n";

    try {
        example1_logging_system();
        example2_event_aggregation();
        example3_command_processing();
        example4_move_only_messages();
        example5_performance_measurement();

        std::cout << "\n=== All examples completed successfully ===\n";
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }

    return 0;
}
