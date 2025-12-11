#include <trlc/threadsafe/core/atomic/atomic_ptr.hpp>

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

    int value = 42;
    AtomicPtr<int> ptr(&value);

    // Load
    int* loaded = ptr.load();
    std::cout << "Loaded value: " << *loaded << "\n";

    // Store
    int new_value = 100;
    ptr.store(&new_value);
    std::cout << "New value: " << *ptr.load() << "\n";

    // Exchange
    int another_value = 200;
    int* old = ptr.exchange(&another_value);
    std::cout << "Exchanged from: " << *old << " to: " << *ptr.load() << "\n";

    std::cout << "\n";
}

// ============================================================================
// Example 2: Memory Ordering
// ============================================================================

void memory_ordering()
{
    std::cout << "=== Memory Ordering ===\n";

    int data = 0;
    AtomicPtr<int> ptr;

    // Producer: publish data with release
    std::thread producer([&]() {
        data = 42;                                    // [1] Write data
        ptr.store(&data, std::memory_order_release);  // [2] Publish with release
    });

    // Consumer: read data with acquire
    std::thread consumer([&]() {
        int* p = ptr.load(std::memory_order_acquire);  // [3] Load with acquire
        while (p == nullptr) {
            p = ptr.load(std::memory_order_acquire);
        }
        // [4] data is guaranteed visible due to acquire-release
        std::cout << "Consumer sees data: " << data << "\n";
    });

    producer.join();
    consumer.join();

    std::cout << "\n";
}

// ============================================================================
// Example 3: Compare-Exchange Loop
// ============================================================================

void compare_exchange_loop()
{
    std::cout << "=== Compare-Exchange Loop ===\n";

    int value1 = 10;
    int value2 = 20;
    AtomicPtr<int> ptr(&value1);

    // CAS loop to update pointer
    int* expected = ptr.load(std::memory_order_relaxed);
    int attempts = 0;

    do {
        ++attempts;
    } while (!ptr.compareExchangeWeak(expected, &value2, std::memory_order_release,
                                      std::memory_order_relaxed));

    std::cout << "Updated pointer in " << attempts << " attempt(s)\n";
    std::cout << "New value: " << *ptr.load() << "\n";

    std::cout << "\n";
}

// ============================================================================
// Example 4: Lock-Free Stack
// ============================================================================

void lock_free_stack()
{
    std::cout << "=== Lock-Free Stack ===\n";

    struct Node {
        int value;
        Node* next;
    };

    AtomicPtr<Node> head;

    // Push function
    auto push = [&](Node* new_node) {
        Node* old_head = head.load(std::memory_order_relaxed);
        do {
            new_node->next = old_head;
        } while (!head.compareExchangeWeak(old_head, new_node, std::memory_order_release,
                                           std::memory_order_relaxed));
    };

    // Pop function
    auto pop = [&]() -> Node* {
        Node* old_head = head.load(std::memory_order_acquire);
        while (old_head != nullptr) {
            Node* new_head = old_head->next;
            if (head.compareExchangeWeak(old_head, new_head, std::memory_order_release,
                                         std::memory_order_acquire)) {
                return old_head;
            }
        }
        return nullptr;
    };

    // Push some nodes
    std::vector<Node> nodes = {{1, nullptr}, {2, nullptr}, {3, nullptr}};
    for (auto& node : nodes) {
        push(&node);
    }

    // Pop nodes
    std::cout << "Popped values: ";
    while (Node* node = pop()) {
        std::cout << node->value << " ";
    }
    std::cout << "\n";

    std::cout << "\n";
}

// ============================================================================
// Example 5: Concurrent Updates
// ============================================================================

void concurrent_updates()
{
    std::cout << "=== Concurrent Updates ===\n";

    constexpr size_t num_threads = 4;
    std::vector<int> values(num_threads);
    AtomicPtr<int> shared_ptr;

    std::vector<std::thread> threads;
    for (size_t i = 0; i < num_threads; ++i) {
        threads.emplace_back([&, i]() {
            values[i] = static_cast<int>(i * 100);
            // Each thread tries to update the pointer
            for (int attempt = 0; attempt < 1000; ++attempt) {
                shared_ptr.store(&values[i], std::memory_order_release);
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    int* final = shared_ptr.load(std::memory_order_acquire);
    if (final) {
        std::cout << "Final value: " << *final << "\n";
    }

    std::cout << "\n";
}

// ============================================================================
// Main
// ============================================================================

int main()
{
    std::cout << "AtomicPtr Examples\n";
    std::cout << "==================\n\n";

    basic_usage();
    memory_ordering();
    compare_exchange_loop();
    lock_free_stack();
    concurrent_updates();

    std::cout << "All examples completed successfully!\n";
    return 0;
}
