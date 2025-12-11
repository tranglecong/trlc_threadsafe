// SPDX-License-Identifier: MIT
// Copyright (c) 2025 Trang Le

#include <trlc/threadsafe/core/memory/storage.hpp>

#include <atomic>
#include <chrono>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

using namespace trlc::threadsafe::core;

// ============================================================================
// Example 1: NodeStorage Basic Usage
// ============================================================================

void node_storage_basic()
{
    std::cout << "=== NodeStorage Basic Usage ===\n";

    NodeStorage<int> storage;

    // Allocate node
    auto* node = storage.allocate();
    std::cout << "Allocated node at: " << node << "\n";

    // Construct value
    node->construct(42);
    std::cout << "Constructed value: " << *node->ptr() << "\n";

    // Destroy and deallocate
    node->destroy();
    storage.deallocate(node);
    std::cout << "Node deallocated\n";

    std::cout << "\n";
}

// ============================================================================
// Example 2: Intrusive Linked List
// ============================================================================

void intrusive_linked_list()
{
    std::cout << "=== Intrusive Linked List ===\n";

    struct Data {
        int id;
        std::string name;

        Data(int i, std::string n) : id(i), name(std::move(n)) {}
    };

    NodeStorage<Data> storage;
    NodeStorage<Data>::Node* head = nullptr;

    // Build list: 3 -> 2 -> 1
    for (int i = 1; i <= 3; ++i) {
        auto* node = storage.allocate();
        node->construct(i, "Item" + std::to_string(i));
        node->next.store(head, std::memory_order_relaxed);
        head = node;
    }

    // Traverse and print
    std::cout << "List contents:\n";
    auto* current = head;
    while (current != nullptr) {
        auto* data = current->ptr();
        std::cout << "  ID: " << data->id << ", Name: " << data->name << "\n";
        current = current->next.load(std::memory_order_relaxed);
    }

    // Cleanup
    current = head;
    while (current != nullptr) {
        auto* next = current->next.load(std::memory_order_relaxed);
        current->destroy();
        storage.deallocate(current);
        current = next;
    }

    std::cout << "\n";
}

// ============================================================================
// Example 3: Node Recycling (Free List)
// ============================================================================

void node_recycling()
{
    std::cout << "=== Node Recycling ===\n";

    NodeStorage<int> storage;

    // Allocate first node
    auto* node1 = storage.allocate();
    node1->construct(100);
    std::cout << "First allocation: " << node1 << " -> " << *node1->ptr() << "\n";

    // Deallocate
    node1->destroy();
    storage.deallocate(node1);
    std::cout << "Deallocated node\n";

    // Allocate again - should reuse same address
    auto* node2 = storage.allocate();
    node2->construct(200);
    std::cout << "Second allocation: " << node2 << " -> " << *node2->ptr() << "\n";

    if (node1 == node2) {
        std::cout << "✓ Node was recycled from free list!\n";
    } else {
        std::cout << "✗ Different node allocated\n";
    }

    node2->destroy();
    storage.deallocate(node2);

    std::cout << "\n";
}

// ============================================================================
// Example 4: Lock-Free Stack Pattern
// ============================================================================

void lock_free_stack_pattern()
{
    std::cout << "=== Lock-Free Stack Pattern ===\n";

    NodeStorage<int> storage;
    std::atomic<NodeStorage<int>::Node*> head{nullptr};

    // Push function
    auto push = [&](int value) {
        auto* node = storage.allocate();
        node->construct(value);

        auto* old_head = head.load(std::memory_order_relaxed);
        do {
            node->next.store(old_head, std::memory_order_relaxed);
        } while (!head.compare_exchange_weak(old_head, node, std::memory_order_release,
                                             std::memory_order_relaxed));

        std::cout << "  Pushed " << value << "\n";
    };

    // Pop function
    auto pop = [&]() -> int {
        auto* old_head = head.load(std::memory_order_acquire);
        while (old_head != nullptr) {
            auto* next = old_head->next.load(std::memory_order_relaxed);
            if (head.compare_exchange_weak(old_head, next, std::memory_order_release,
                                           std::memory_order_acquire)) {
                int value = *old_head->ptr();
                old_head->destroy();
                storage.deallocate(old_head);
                std::cout << "  Popped " << value << "\n";
                return value;
            }
        }
        std::cout << "  Stack empty\n";
        return -1;
    };

    // Test push/pop
    std::cout << "Push operations:\n";
    push(10);
    push(20);
    push(30);

    std::cout << "\nPop operations:\n";
    pop();
    pop();
    pop();
    pop();  // Empty

    std::cout << "\n";
}

// ============================================================================
// Example 5: ShardedStorage Basic Usage
// ============================================================================

void sharded_storage_basic()
{
    std::cout << "=== ShardedStorage Basic Usage ===\n";

    ShardedStorage<int, 4> storage;

    std::cout << "Number of shards: " << ShardedStorage<int, 4>::numShards() << "\n";

    // Initialize shards
    for (size_t i = 0; i < 4; ++i) {
        storage.shard(i) = static_cast<int>(i * 100);
    }

    // Access shards directly
    std::cout << "\nDirect shard access:\n";
    for (size_t i = 0; i < 4; ++i) {
        std::cout << "  shard[" << i << "] = " << storage.shard(i) << "\n";
    }

    std::cout << "\n";
}

// ============================================================================
// Example 6: ShardedStorage with Keys
// ============================================================================

void sharded_storage_keys()
{
    std::cout << "=== ShardedStorage Key Distribution ===\n";

    ShardedStorage<int, 16> storage;

    // Initialize all shards to 0
    for (size_t i = 0; i < 16; ++i) {
        storage.shard(i) = 0;
    }

    // Distribute keys across shards
    std::vector<std::string> keys = {"user:1",    "user:2",    "user:3",    "user:4",
                                     "user:5",    "session:a", "session:b", "session:c",
                                     "session:d", "cache:x",   "cache:y",   "cache:z"};

    std::cout << "Key distribution:\n";
    for (const auto& key : keys) {
        size_t shard_idx = ShardedStorage<int, 16>::shardIndex(key);
        storage.shardFor(key) += 1;
        std::cout << "  \"" << key << "\" -> shard " << shard_idx << "\n";
    }

    // Show shard loads
    std::cout << "\nShard loads:\n";
    for (size_t i = 0; i < 16; ++i) {
        int count = storage.shard(i);
        if (count > 0) {
            std::cout << "  shard[" << i << "]: " << count << " keys\n";
        }
    }

    std::cout << "\n";
}

// ============================================================================
// Example 7: Concurrent Map Pattern
// ============================================================================

void concurrent_map_pattern()
{
    std::cout << "=== Concurrent Map Pattern ===\n";

    struct Shard {
        std::atomic<int> counter{0};
    };

    ShardedStorage<Shard, 16> storage;

    constexpr size_t num_threads = 4;
    constexpr size_t ops_per_thread = 1000;

    std::vector<std::thread> threads;
    for (size_t t = 0; t < num_threads; ++t) {
        threads.emplace_back([&, t]() {
            for (size_t i = 0; i < ops_per_thread; ++i) {
                int key = static_cast<int>(t * ops_per_thread + i);
                auto& shard = storage.shardFor(key);
                shard.counter.fetch_add(1, std::memory_order_relaxed);
            }
        });
    }

    std::cout << "Running " << num_threads << " threads with " << ops_per_thread
              << " operations each...\n";

    for (auto& thread : threads) {
        thread.join();
    }

    // Count total operations
    int total = 0;
    int non_empty_shards = 0;
    for (size_t i = 0; i < 16; ++i) {
        int count = storage.shard(i).counter.load();
        if (count > 0) {
            ++non_empty_shards;
            total += count;
        }
    }

    std::cout << "Total operations: " << total << "\n";
    std::cout << "Non-empty shards: " << non_empty_shards << " / 16\n";
    std::cout << "Average per shard: " << (total / non_empty_shards) << "\n";

    std::cout << "\n";
}

// ============================================================================
// Example 8: Contention Reduction Demo
// ============================================================================

void contention_reduction()
{
    std::cout << "=== Contention Reduction ===\n";

    struct SingleShard {
        std::atomic<int> counter{0};
    };

    struct MultiShard {
        ShardedStorage<std::atomic<int>, 16> counters;
    };

    constexpr size_t num_threads = 8;
    constexpr size_t iterations = 100000;

    // Test 1: Single counter (high contention)
    SingleShard single;
    auto start1 = std::chrono::high_resolution_clock::now();
    {
        std::vector<std::thread> threads;
        for (size_t t = 0; t < num_threads; ++t) {
            threads.emplace_back([&]() {
                for (size_t i = 0; i < iterations; ++i) {
                    single.counter.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }
        for (auto& t : threads)
            t.join();
    }
    auto end1 = std::chrono::high_resolution_clock::now();
    auto duration1 = std::chrono::duration_cast<std::chrono::milliseconds>(end1 - start1).count();

    // Test 2: Sharded counters (low contention)
    MultiShard multi;
    for (size_t i = 0; i < 16; ++i) {
        multi.counters.shard(i).store(0);
    }

    auto start2 = std::chrono::high_resolution_clock::now();
    {
        std::vector<std::thread> threads;
        for (size_t t = 0; t < num_threads; ++t) {
            threads.emplace_back([&, t]() {
                for (size_t i = 0; i < iterations; ++i) {
                    int key = static_cast<int>(t * iterations + i);
                    multi.counters.shardFor(key).fetch_add(1, std::memory_order_relaxed);
                }
            });
        }
        for (auto& t : threads)
            t.join();
    }
    auto end2 = std::chrono::high_resolution_clock::now();
    auto duration2 = std::chrono::duration_cast<std::chrono::milliseconds>(end2 - start2).count();

    std::cout << "Threads: " << num_threads << ", Iterations: " << iterations << "\n";
    std::cout << "Single counter: " << duration1 << " ms\n";
    std::cout << "Sharded (16): " << duration2 << " ms\n";
    std::cout << "Speedup: " << (static_cast<double>(duration1) / duration2) << "x faster\n";

    std::cout << "\n";
}

// ============================================================================
// Main
// ============================================================================

int main()
{
    std::cout << "Storage Examples\n";
    std::cout << "================\n\n";

    node_storage_basic();
    intrusive_linked_list();
    node_recycling();
    lock_free_stack_pattern();
    sharded_storage_basic();
    sharded_storage_keys();
    concurrent_map_pattern();
    contention_reduction();

    std::cout << "All examples completed successfully!\n";
    return 0;
}
