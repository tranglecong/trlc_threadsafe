#include <trlc/threadsafe/core/memory/cache_aligned.hpp>

#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>
#include <vector>

using namespace trlc::threadsafe::core;

// ============================================================================
// Example 1: Basic Usage
// ============================================================================

void basic_usage()
{
    std::cout << "=== Basic Usage ===\n";

    // Simple cache-aligned integer
    CacheAligned<int> aligned_int(42);
    std::cout << "Value: " << aligned_int.value << "\n";
    std::cout << "Via dereference: " << *aligned_int << "\n";

    // Cache-aligned atomic counter
    CacheAligned<std::atomic<uint64_t>> counter{0};
    counter.value.fetch_add(100);
    std::cout << "Counter: " << counter.value.load() << "\n";

    std::cout << "\n";
}

// ============================================================================
// Example 2: Prevent False Sharing
// ============================================================================

void false_sharing_demo()
{
    std::cout << "=== False Sharing Prevention ===\n";

    // ❌ WITHOUT CacheAligned - False sharing
    struct BadCounters {
        std::atomic<uint64_t> producer_count;
        std::atomic<uint64_t> consumer_count;
    };

    // ✅ WITH CacheAligned - No false sharing
    struct GoodCounters {
        CacheAligned<std::atomic<uint64_t>> producer_count;
        CacheAligned<std::atomic<uint64_t>> consumer_count;
    };

    std::cout << "Bad counters size: " << sizeof(BadCounters) << " bytes\n";
    std::cout << "Good counters size: " << sizeof(GoodCounters) << " bytes\n";
    std::cout << "Cache line size: " << CACHE_LINE_SIZE << " bytes\n";

    GoodCounters counters{};
    counters.producer_count.value.store(0);
    counters.consumer_count.value.store(0);

    // Verify they're on different cache lines
    auto prod_addr = reinterpret_cast<uintptr_t>(&counters.producer_count);
    auto cons_addr = reinterpret_cast<uintptr_t>(&counters.consumer_count);
    auto distance = std::abs(static_cast<intptr_t>(cons_addr - prod_addr));

    std::cout << "Distance between counters: " << distance << " bytes\n";
    std::cout << "On different cache lines: "
              << (static_cast<size_t>(distance) >= CACHE_LINE_SIZE ? "YES" : "NO") << "\n";

    std::cout << "\n";
}

// ============================================================================
// Example 3: Producer-Consumer Pattern
// ============================================================================

void producer_consumer_pattern()
{
    std::cout << "=== Producer-Consumer Pattern ===\n";

    struct Metrics {
        CacheAligned<std::atomic<uint64_t>> produced;
        CacheAligned<std::atomic<uint64_t>> consumed;
    };

    Metrics metrics{};
    metrics.produced.value.store(0);
    metrics.consumed.value.store(0);

    constexpr uint64_t items = 1'000'000;

    // Producer thread
    std::thread producer([&]() {
        for (uint64_t i = 0; i < items; ++i) {
            metrics.produced.value.fetch_add(1, std::memory_order_release);
        }
    });

    // Consumer thread
    std::thread consumer([&]() {
        for (uint64_t i = 0; i < items; ++i) {
            metrics.consumed.value.fetch_add(1, std::memory_order_release);
        }
    });

    producer.join();
    consumer.join();

    std::cout << "Produced: " << metrics.produced.value.load() << "\n";
    std::cout << "Consumed: " << metrics.consumed.value.load() << "\n";

    std::cout << "\n";
}

// ============================================================================
// Example 4: Per-Thread Counters
// ============================================================================

void per_thread_counters()
{
    std::cout << "=== Per-Thread Counters ===\n";

    constexpr size_t num_threads = 4;
    std::vector<CacheAligned<std::atomic<uint64_t>>> counters(num_threads);

    // Initialize
    for (auto& counter : counters) {
        counter.value.store(0);
    }

    // Each thread increments its own counter
    std::vector<std::thread> threads;
    constexpr uint64_t increments = 100'000;

    for (size_t i = 0; i < num_threads; ++i) {
        threads.emplace_back([&, i]() {
            for (uint64_t j = 0; j < increments; ++j) {
                counters[i].value.fetch_add(1, std::memory_order_relaxed);
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    // Print results
    uint64_t total = 0;
    for (size_t i = 0; i < num_threads; ++i) {
        uint64_t count = counters[i].value.load();
        std::cout << "Thread " << i << ": " << count << " increments\n";
        total += count;
    }
    std::cout << "Total: " << total << " increments\n";

    std::cout << "\n";
}

// ============================================================================
// Example 5: CachelinePad for Struct Padding
// ============================================================================

void cacheline_pad_usage()
{
    std::cout << "=== CachelinePad Usage ===\n";

    struct Node {
        int data;
        CachelinePad<> pad;  // Prevent false sharing with next field
        std::atomic<Node*> next;
    };

    std::cout << "Node size: " << sizeof(Node) << " bytes\n";
    std::cout << "Includes cache line padding: YES\n";

    Node node{42, {}, nullptr};
    std::cout << "Node data: " << node.data << "\n";

    std::cout << "\n";
}

// ============================================================================
// Main
// ============================================================================

int main()
{
    std::cout << "CacheAligned Examples\n";
    std::cout << "====================\n\n";

    basic_usage();
    false_sharing_demo();
    producer_consumer_pattern();
    per_thread_counters();
    cacheline_pad_usage();

    std::cout << "All examples completed successfully!\n";
    return 0;
}
