// TRLC-ThreadSafe v2.0 - Reclamation Examples
// Copyright (c) 2025 trlc
// SPDX-License-Identifier: MIT

#include <atomic>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <thread>
#include <vector>

#include "trlc/threadsafe/core/atomic/reclamation.hpp"
#include "trlc/threadsafe/core/sync/backoff.hpp"

using namespace trlc::threadsafe::core;

// Simple node structure for examples
struct Node {
    int value;
    std::atomic<Node*> next{nullptr};

    explicit Node(int v) : value(v) {}
};

// =============================================================================
// Example 1: Basic Epoch-Based Reclamation
// =============================================================================

void example_epoch_basic()
{
    std::cout << "\n=== Example 1: Basic Epoch-Based Reclamation ===\n";

    EpochReclamation reclamation;

    std::cout << "Initial epoch: " << reclamation.currentEpoch() << "\n";
    std::cout << "Active threads: " << reclamation.activeThreads() << "\n\n";

    // Allocate some nodes
    std::vector<Node*> nodes;
    for (int i = 0; i < 10; ++i) {
        nodes.push_back(new Node(i));
    }

    std::cout << "Created 10 nodes\n";

    // Pin current thread
    {
        auto guard = reclamation.pin();
        std::cout << "Thread pinned to epoch " << guard.epoch() << "\n";
        std::cout << "Active threads: " << reclamation.activeThreads() << "\n";

        // Retire nodes
        for (auto* node : nodes) {
            reclamation.retire(node);
        }

        std::cout << "Retired 10 nodes (not yet reclaimed)\n";
    }  // Unpin

    std::cout << "Thread unpinned\n";
    std::cout << "Active threads: " << reclamation.activeThreads() << "\n";

    // Trigger reclamation
    std::cout << "\nTriggering reclamation...\n";
    for (int i = 0; i < 10; ++i) {
        reclamation.tryReclaim();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    std::cout << "Nodes reclaimed\n";
}

// =============================================================================
// Example 2: Lock-Free Stack with Epoch Reclamation
// =============================================================================

class LockFreeStackEpoch
{
  public:
    LockFreeStackEpoch() = default;

    ~LockFreeStackEpoch()
    {
        // Pop all remaining nodes
        while (pop()) {}
    }

    void push(int value)
    {
        auto guard = _reclamation.pin();

        auto* new_node = new Node(value);
        Node* old_head = _head.load(std::memory_order_relaxed);

        SpinThenPark<100> backoff;
        while (!_head.compare_exchange_weak(old_head, new_node, std::memory_order_release,
                                            std::memory_order_relaxed)) {
            new_node->next.store(old_head, std::memory_order_relaxed);
            backoff.backoff();
        }

        new_node->next.store(old_head, std::memory_order_relaxed);
    }

    bool pop(int* value_out = nullptr)
    {
        auto guard = _reclamation.pin();

        Node* old_head = _head.load(std::memory_order_acquire);

        SpinThenPark<100> backoff;
        while (old_head) {
            Node* next = old_head->next.load(std::memory_order_relaxed);

            if (_head.compare_exchange_weak(old_head, next, std::memory_order_acquire,
                                            std::memory_order_relaxed)) {
                if (value_out) {
                    *value_out = old_head->value;
                }

                // Safely retire old head
                _reclamation.retire(old_head);
                return true;
            }

            backoff.backoff();
        }

        return false;
    }

    bool empty() const { return _head.load(std::memory_order_acquire) == nullptr; }

  private:
    std::atomic<Node*> _head{nullptr};
    EpochReclamation _reclamation;
};

void example_lockfree_stack_epoch()
{
    std::cout << "\n=== Example 2: Lock-Free Stack with Epoch Reclamation ===\n";

    LockFreeStackEpoch stack;

    constexpr int kThreads = 4;
    constexpr int kOpsPerThread = 10000;

    std::cout << "Starting " << kThreads << " threads doing " << kOpsPerThread << " ops each\n";

    auto start = std::chrono::high_resolution_clock::now();

    // Concurrent push
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&stack, t]() {
            for (int i = 0; i < kOpsPerThread; ++i) {
                stack.push(t * kOpsPerThread + i);
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    auto mid = std::chrono::high_resolution_clock::now();
    auto push_duration = std::chrono::duration_cast<std::chrono::milliseconds>(mid - start);

    std::cout << "Push completed in " << push_duration.count() << " ms\n";

    // Concurrent pop
    std::atomic<int> pop_count{0};
    threads.clear();

    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&stack, &pop_count]() {
            int value;
            while (stack.pop(&value)) {
                pop_count.fetch_add(1, std::memory_order_relaxed);
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    auto end = std::chrono::high_resolution_clock::now();
    auto pop_duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - mid);

    std::cout << "Pop completed in " << pop_duration.count() << " ms\n";
    std::cout << "Popped " << pop_count.load() << " items\n";
    std::cout << "Stack empty: " << (stack.empty() ? "yes" : "no") << "\n";
}

// =============================================================================
// Example 3: Hazard Pointer Basic Usage
// =============================================================================

void example_hazard_pointer_basic()
{
    std::cout << "\n=== Example 3: Hazard Pointer Basic Usage ===\n";

    HazardPointerManager mgr(2);  // 2 hazards per thread

    std::atomic<Node*> shared_ptr{new Node(42)};

    std::cout << "Created shared pointer with value 42\n";

    // Protect pointer
    {
        auto hp = mgr.acquire();
        std::cout << "Acquired hazard pointer\n";

        Node* safe_ptr = hp.protect(shared_ptr);
        std::cout << "Protected pointer, value = " << safe_ptr->value << "\n";

        // Try to retire (will not be reclaimed while protected)
        Node* to_retire = shared_ptr.exchange(nullptr);
        mgr.retire(to_retire);
        std::cout << "Retired pointer (but still protected)\n";

        mgr.scan();
        std::cout << "Scanned hazards (pointer not reclaimed due to protection)\n";

        // Can still safely access
        std::cout << "Safe access: value = " << safe_ptr->value << "\n";
    }  // hp destroyed, protection removed

    std::cout << "Hazard pointer released\n";

    // Now can be reclaimed
    mgr.scan();
    std::cout << "Scanned again (pointer now reclaimed)\n";
}

// =============================================================================
// Example 4: Lock-Free Stack with Hazard Pointers
// =============================================================================

class LockFreeStackHazard
{
  public:
    LockFreeStackHazard() = default;

    ~LockFreeStackHazard()
    {
        while (pop()) {}
    }

    void push(int value)
    {
        auto* new_node = new Node(value);
        Node* old_head = _head.load(std::memory_order_relaxed);

        SpinThenPark<100> backoff;
        do {
            new_node->next.store(old_head, std::memory_order_relaxed);
            backoff.backoff();
        } while (!_head.compare_exchange_weak(old_head, new_node, std::memory_order_release,
                                              std::memory_order_relaxed));
    }

    bool pop(int* value_out = nullptr)
    {
        auto hp = _mgr.acquire();

        Node* old_head;
        SpinThenPark<100> backoff;

        do {
            old_head = hp.protect(_head);
            if (!old_head) {
                return false;
            }

            Node* next = old_head->next.load(std::memory_order_relaxed);

            if (_head.compare_exchange_weak(old_head, next, std::memory_order_acquire,
                                            std::memory_order_relaxed)) {
                if (value_out) {
                    *value_out = old_head->value;
                }

                _mgr.retire(old_head);
                return true;
            }

            backoff.backoff();
        } while (true);
    }

  private:
    std::atomic<Node*> _head{nullptr};
    HazardPointerManager _mgr{1};  // 1 hazard per thread
};

void example_lockfree_stack_hazard()
{
    std::cout << "\n=== Example 4: Lock-Free Stack with Hazard Pointers ===\n";

    LockFreeStackHazard stack;

    constexpr int kThreads = 4;
    constexpr int kOpsPerThread = 10000;

    std::cout << "Starting " << kThreads << " threads doing " << kOpsPerThread << " ops each\n";

    auto start = std::chrono::high_resolution_clock::now();

    // Concurrent operations
    std::atomic<int> push_count{0};
    std::atomic<int> pop_count{0};

    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&stack, &push_count, &pop_count, t]() {
            // Mix of push and pop operations
            for (int i = 0; i < kOpsPerThread; ++i) {
                if (i % 2 == 0) {
                    stack.push(t * kOpsPerThread + i);
                    push_count.fetch_add(1, std::memory_order_relaxed);
                } else {
                    int value;
                    if (stack.pop(&value)) {
                        pop_count.fetch_add(1, std::memory_order_relaxed);
                    }
                }
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    auto end = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);

    std::cout << "Completed in " << duration.count() << " ms\n";
    std::cout << "Pushes: " << push_count.load() << "\n";
    std::cout << "Pops: " << pop_count.load() << "\n";
}

// =============================================================================
// Example 5: Comparing Reclamation Strategies
// =============================================================================

void example_compare_strategies()
{
    std::cout << "\n=== Example 5: Comparing Reclamation Strategies ===\n";

    constexpr int kThreads = 4;
    constexpr int kOpsPerThread = 5000;

    // Epoch-based reclamation
    {
        std::cout << "\nEpoch-based reclamation:\n";
        LockFreeStackEpoch stack;

        auto start = std::chrono::high_resolution_clock::now();

        std::vector<std::thread> threads;
        for (int t = 0; t < kThreads; ++t) {
            threads.emplace_back([&stack, t]() {
                for (int i = 0; i < kOpsPerThread; ++i) {
                    stack.push(t * kOpsPerThread + i);
                }
                for (int i = 0; i < kOpsPerThread; ++i) {
                    stack.pop();
                }
            });
        }

        for (auto& thread : threads) {
            thread.join();
        }

        auto end = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);

        std::cout << "  Duration: " << duration.count() << " ms\n";
        std::cout << "  Characteristics: Low overhead, delayed reclamation\n";
    }

    // Hazard pointer reclamation
    {
        std::cout << "\nHazard pointer reclamation:\n";
        LockFreeStackHazard stack;

        auto start = std::chrono::high_resolution_clock::now();

        std::vector<std::thread> threads;
        for (int t = 0; t < kThreads; ++t) {
            threads.emplace_back([&stack, t]() {
                for (int i = 0; i < kOpsPerThread; ++i) {
                    stack.push(t * kOpsPerThread + i);
                }
                for (int i = 0; i < kOpsPerThread; ++i) {
                    stack.pop();
                }
            });
        }

        for (auto& thread : threads) {
            thread.join();
        }

        auto end = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);

        std::cout << "  Duration: " << duration.count() << " ms\n";
        std::cout << "  Characteristics: Higher overhead, immediate reclamation\n";
    }

    std::cout << "\nRecommendation:\n";
    std::cout << "  - Use Epoch-based for most cases (best balance)\n";
    std::cout << "  - Use Hazard pointers for unpredictable access patterns\n";
}

// =============================================================================
// Main
// =============================================================================

int main()
{
    std::cout << "TRLC-ThreadSafe Reclamation Examples\n";
    std::cout << "=====================================\n";

    example_epoch_basic();
    example_lockfree_stack_epoch();
    example_hazard_pointer_basic();
    example_lockfree_stack_hazard();
    example_compare_strategies();

    std::cout << "\n=== All examples completed successfully ===\n";
    return 0;
}
