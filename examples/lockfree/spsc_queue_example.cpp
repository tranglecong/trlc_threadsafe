// SPDX-License-Identifier: MIT
// Copyright (c) 2025 Trang Le

#include <trlc/threadsafe/lockfree/spsc_queue.hpp>

#include <chrono>
#include <cmath>
#include <iostream>
#include <thread>
#include <vector>

using namespace trlc::threadsafe::lockfree;

// ============================================================================
// Example 1: Basic Producer-Consumer Pattern
// ============================================================================

void example_basic_producer_consumer()
{
    std::cout << "\n=== Example 1: Basic Producer-Consumer ===" << std::endl;

    SPSCQueue<int, 128> queue;
    constexpr int num_items = 1000;

    // Producer thread: push numbers 0-999
    std::thread producer([&] {
        for (int i = 0; i < num_items; ++i) {
            while (!queue.tryPush(i)) {
                // Spin if queue is full
            }
        }
        std::cout << "Producer: Sent " << num_items << " items" << std::endl;
    });

    // Consumer thread: pop and verify
    std::thread consumer([&] {
        int sum = 0;
        for (int i = 0; i < num_items; ++i) {
            while (true) {
                if (auto value = queue.tryPop()) {
                    sum += value.value();
                    break;
                }
            }
        }
        std::cout << "Consumer: Received " << num_items << " items, sum = " << sum << std::endl;
        std::cout << "Expected sum: " << (num_items * (num_items - 1) / 2) << std::endl;
    });

    producer.join();
    consumer.join();
}

// ============================================================================
// Example 2: High-Throughput Event Processing
// ============================================================================

struct Event {
    int id;
    std::chrono::steady_clock::time_point timestamp;

    Event() : id(0), timestamp() {}
    Event(int id_) : id(id_), timestamp(std::chrono::steady_clock::now()) {}
};

void example_high_throughput()
{
    std::cout << "\n=== Example 2: High-Throughput Event Processing ===" << std::endl;

    SPSCQueue<Event, 4096> event_queue;
    constexpr int num_events = 1000000;

    auto start = std::chrono::steady_clock::now();

    // Producer: generate events as fast as possible
    std::thread producer([&] {
        for (int i = 0; i < num_events; ++i) {
            while (!event_queue.tryPush(Event{i})) {
                // Spin
            }
        }
    });

    // Consumer: process events
    std::thread consumer([&] {
        int processed = 0;
        while (processed < num_events) {
            if (auto event = event_queue.tryPop()) {
                // Simulate light processing
                [[maybe_unused]] volatile int x = event.value().id * 2;
                ++processed;
            }
        }
    });

    producer.join();
    consumer.join();

    auto end = std::chrono::steady_clock::now();
    auto duration_ms = std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count();
    double throughput = (num_events * 1000.0) / duration_ms;

    std::cout << "Processed " << num_events << " events in " << duration_ms << " ms" << std::endl;
    std::cout << "Throughput: " << static_cast<int>(throughput) << " events/sec" << std::endl;
}

// ============================================================================
// Example 3: Audio Buffer Pattern (Real-Time)
// ============================================================================

struct AudioSample {
    float left;
    float right;

    AudioSample(float l = 0.0f, float r = 0.0f) : left(l), right(r) {}
};

void example_audio_buffer()
{
    std::cout << "\n=== Example 3: Audio Buffer Pattern ===" << std::endl;

    // Audio buffer: 44.1kHz sample rate, ~100ms buffer
    SPSCQueue<AudioSample, 8192> audio_queue;

    constexpr int sample_rate = 44100;
    constexpr int duration_seconds = 2;
    constexpr int total_samples = sample_rate * duration_seconds;

    // Producer: generate sine wave samples
    std::thread producer([&] {
        constexpr float frequency = 440.0f;  // A4 note
        for (int i = 0; i < total_samples; ++i) {
            float t = static_cast<float>(i) / sample_rate;
            float value = 0.5f * std::sin(2.0f * 3.14159f * frequency * t);

            while (!audio_queue.tryPush(AudioSample{value, value})) {
                // Real-time: must not block
                std::this_thread::yield();
            }
        }
    });

    // Consumer: "play" audio (just count samples)
    std::thread consumer([&] {
        int samples_played = 0;
        auto start = std::chrono::steady_clock::now();

        while (samples_played < total_samples) {
            if (auto sample = audio_queue.tryPop()) {
                // Simulate audio output
                samples_played++;

                // Real-time constraint: maintain sample rate
                if (samples_played % 1000 == 0) {
                    auto now = std::chrono::steady_clock::now();
                    auto elapsed_ms =
                        std::chrono::duration_cast<std::chrono::milliseconds>(now - start).count();
                    auto expected_ms = (samples_played * 1000) / sample_rate;

                    // Add delay if we're too fast
                    if (elapsed_ms < expected_ms) {
                        std::this_thread::sleep_for(
                            std::chrono::milliseconds(expected_ms - elapsed_ms));
                    }
                }
            } else {
                // Buffer underrun - in real application, would output silence
                std::this_thread::yield();
            }
        }
    });

    producer.join();
    consumer.join();

    std::cout << "Played " << total_samples << " audio samples (" << duration_seconds << " seconds)"
              << std::endl;
    std::cout << "Sample rate: " << sample_rate << " Hz" << std::endl;
}

// ============================================================================
// Example 4: Move-Only Types (e.g., std::unique_ptr)
// ============================================================================

void example_move_only_types()
{
    std::cout << "\n=== Example 4: Move-Only Types ===" << std::endl;

    SPSCQueue<std::unique_ptr<std::string>, 64> queue;
    constexpr int num_messages = 100;

    // Producer: send unique_ptr messages
    std::thread producer([&] {
        for (int i = 0; i < num_messages; ++i) {
            auto msg = std::make_unique<std::string>("Message " + std::to_string(i));
            while (!queue.tryPush(std::move(msg))) {
                // Spin
            }
        }
    });

    // Consumer: receive and process
    std::thread consumer([&] {
        int received = 0;
        while (received < num_messages) {
            if (auto msg_ptr = queue.tryPop()) {
                // We now own the unique_ptr
                auto& msg = msg_ptr.value();
                if (received % 25 == 0) {
                    std::cout << "Received: " << *msg << std::endl;
                }
                ++received;
            }
        }
    });

    producer.join();
    consumer.join();

    std::cout << "Transferred " << num_messages << " unique_ptr messages" << std::endl;
}

// ============================================================================
// Example 5: Performance Measurement
// ============================================================================

void example_performance_measurement()
{
    std::cout << "\n=== Example 5: Performance Measurement ===" << std::endl;

    SPSCQueue<int, 1024> queue;
    constexpr int iterations = 100000;

    // Warmup
    for (int i = 0; i < 1000; ++i) {
        queue.tryPush(i);
        queue.tryPop();
    }

    // Measure push throughput
    auto start_push = std::chrono::high_resolution_clock::now();
    for (int i = 0; i < iterations; ++i) {
        queue.tryPush(i);
    }
    auto end_push = std::chrono::high_resolution_clock::now();

    // Measure pop throughput
    auto start_pop = std::chrono::high_resolution_clock::now();
    for (int i = 0; i < iterations; ++i) {
        queue.tryPop();
    }
    auto end_pop = std::chrono::high_resolution_clock::now();

    auto push_ns =
        std::chrono::duration_cast<std::chrono::nanoseconds>(end_push - start_push).count();
    auto pop_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(end_pop - start_pop).count();

    std::cout << "Single-threaded performance:" << std::endl;
    std::cout << "  Push: " << (push_ns / iterations) << " ns/op ("
              << (iterations * 1000000000LL / push_ns) << " ops/sec)" << std::endl;
    std::cout << "  Pop:  " << (pop_ns / iterations) << " ns/op ("
              << (iterations * 1000000000LL / pop_ns) << " ops/sec)" << std::endl;
}

// ============================================================================
// Main
// ============================================================================

int main()
{
    std::cout << "TRLC-ThreadSafe SPSCQueue Examples" << std::endl;
    std::cout << "===================================" << std::endl;

    example_basic_producer_consumer();
    example_high_throughput();
    example_audio_buffer();
    example_move_only_types();
    example_performance_measurement();

    std::cout << "\n✅ All examples completed successfully!" << std::endl;

    return 0;
}
