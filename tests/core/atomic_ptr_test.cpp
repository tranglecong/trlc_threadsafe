#include <trlc/threadsafe/core/atomic/atomic_ptr.hpp>

#include <gtest/gtest.h>

#include <thread>
#include <vector>

using namespace trlc::threadsafe::core;

// ============================================================================
// Basic Tests
// ============================================================================

TEST(AtomicPtr, DefaultConstruction)
{
    AtomicPtr<int> ptr;
    EXPECT_EQ(ptr.load(), nullptr);
    EXPECT_TRUE(ptr.isNull());
}

TEST(AtomicPtr, ValueConstruction)
{
    int value = 42;
    AtomicPtr<int> ptr(&value);
    EXPECT_EQ(ptr.load(), &value);
    EXPECT_FALSE(ptr.isNull());
}

// ============================================================================
// Load/Store Tests
// ============================================================================

TEST(AtomicPtr, LoadStore)
{
    int value1 = 10;
    int value2 = 20;

    AtomicPtr<int> ptr(&value1);
    EXPECT_EQ(ptr.load(), &value1);

    ptr.store(&value2);
    EXPECT_EQ(ptr.load(), &value2);

    ptr.store(nullptr);
    EXPECT_TRUE(ptr.isNull());
}

TEST(AtomicPtr, LoadStoreMemoryOrders)
{
    int value = 42;
    AtomicPtr<int> ptr;

    // Release store
    ptr.store(&value, std::memory_order_release);

    // Acquire load
    int* loaded = ptr.load(std::memory_order_acquire);
    EXPECT_EQ(loaded, &value);

    // Relaxed operations
    ptr.store(nullptr, std::memory_order_relaxed);
    EXPECT_EQ(ptr.load(std::memory_order_relaxed), nullptr);
}

TEST(AtomicPtr, ConversionOperator)
{
    int value = 42;
    AtomicPtr<int> ptr(&value);

    int* raw = static_cast<int*>(ptr);
    EXPECT_EQ(raw, &value);
}

TEST(AtomicPtr, AssignmentOperator)
{
    int value = 42;
    AtomicPtr<int> ptr;

    ptr = &value;
    EXPECT_EQ(ptr.load(), &value);
}

// ============================================================================
// Exchange Tests
// ============================================================================

TEST(AtomicPtr, Exchange)
{
    int value1 = 10;
    int value2 = 20;

    AtomicPtr<int> ptr(&value1);

    int* old = ptr.exchange(&value2);
    EXPECT_EQ(old, &value1);
    EXPECT_EQ(ptr.load(), &value2);
}

TEST(AtomicPtr, ExchangeWithNull)
{
    int value = 42;
    AtomicPtr<int> ptr(&value);

    int* old = ptr.exchange(nullptr);
    EXPECT_EQ(old, &value);
    EXPECT_TRUE(ptr.isNull());
}

// ============================================================================
// Compare-Exchange Tests (Weak)
// ============================================================================

TEST(AtomicPtr, CompareExchangeWeakSuccess)
{
    int value1 = 10;
    int value2 = 20;

    AtomicPtr<int> ptr(&value1);
    int* expected = &value1;

    bool success = ptr.compareExchangeWeak(expected, &value2, std::memory_order_seq_cst,
                                           std::memory_order_seq_cst);
    EXPECT_TRUE(success);
    EXPECT_EQ(ptr.load(), &value2);
    EXPECT_EQ(expected, &value1);  // Expected not modified on success
}

TEST(AtomicPtr, CompareExchangeWeakFailure)
{
    int value1 = 10;
    int value2 = 20;
    int value3 = 30;

    AtomicPtr<int> ptr(&value1);
    int* expected = &value2;  // Wrong expected value

    bool success = ptr.compareExchangeWeak(expected, &value3, std::memory_order_seq_cst,
                                           std::memory_order_seq_cst);
    EXPECT_FALSE(success);
    EXPECT_EQ(ptr.load(), &value1);  // Unchanged
    EXPECT_EQ(expected, &value1);    // Updated with actual value
}

TEST(AtomicPtr, CompareExchangeWeakLoop)
{
    int value = 42;
    AtomicPtr<int> ptr(&value);

    // Typical CAS loop pattern
    int* old_val = ptr.load(std::memory_order_relaxed);
    int* new_val = nullptr;

    int attempts = 0;
    do {
        ++attempts;
    } while (!ptr.compareExchangeWeak(old_val, new_val, std::memory_order_release,
                                      std::memory_order_relaxed));

    EXPECT_GT(attempts, 0);
    EXPECT_TRUE(ptr.isNull());
}

// ============================================================================
// Compare-Exchange Tests (Strong)
// ============================================================================

TEST(AtomicPtr, CompareExchangeStrongSuccess)
{
    int value1 = 10;
    int value2 = 20;

    AtomicPtr<int> ptr(&value1);
    int* expected = &value1;

    bool success = ptr.compareExchangeStrong(expected, &value2, std::memory_order_seq_cst,
                                             std::memory_order_seq_cst);
    EXPECT_TRUE(success);
    EXPECT_EQ(ptr.load(), &value2);
}

TEST(AtomicPtr, CompareExchangeStrongFailure)
{
    int value1 = 10;
    int value2 = 20;
    int value3 = 30;

    AtomicPtr<int> ptr(&value1);
    int* expected = &value2;

    bool success = ptr.compareExchangeStrong(expected, &value3, std::memory_order_seq_cst,
                                             std::memory_order_seq_cst);
    EXPECT_FALSE(success);
    EXPECT_EQ(ptr.load(), &value1);
    EXPECT_EQ(expected, &value1);
}

// ============================================================================
// Multithreaded Tests
// ============================================================================

TEST(AtomicPtr, ConcurrentStores)
{
    constexpr size_t num_threads = 4;
    std::vector<int> values(num_threads);
    AtomicPtr<int> ptr;

    std::vector<std::thread> threads;
    for (size_t i = 0; i < num_threads; ++i) {
        threads.emplace_back([&, i]() {
            values[i] = static_cast<int>(i);
            ptr.store(&values[i], std::memory_order_release);
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    // Final value should be one of the stored values
    int* final_ptr = ptr.load(std::memory_order_acquire);
    bool found = false;
    for (size_t i = 0; i < num_threads; ++i) {
        if (final_ptr == &values[i]) {
            found = true;
            break;
        }
    }
    EXPECT_TRUE(found);
}

TEST(AtomicPtr, ConcurrentExchanges)
{
    constexpr size_t num_threads = 4;
    constexpr size_t iterations = 1000;

    std::vector<int> values(num_threads);
    AtomicPtr<int> ptr(&values[0]);

    std::vector<std::thread> threads;
    for (size_t i = 0; i < num_threads; ++i) {
        threads.emplace_back([&, i]() {
            for (size_t j = 0; j < iterations; ++j) {
                (void)ptr.exchange(&values[i]);
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    // Final pointer should be valid
    int* final_ptr = ptr.load();
    EXPECT_NE(final_ptr, nullptr);
}

TEST(AtomicPtr, LockFreeStackPush)
{
    struct Node {
        int value;
        Node* next;
    };

    AtomicPtr<Node> head;
    constexpr size_t num_threads = 4;
    constexpr size_t nodes_per_thread = 100;

    std::vector<std::thread> threads;
    std::vector<std::vector<Node>> node_storage(num_threads);

    for (size_t t = 0; t < num_threads; ++t) {
        node_storage[t].resize(nodes_per_thread);
        threads.emplace_back([&, t]() {
            for (size_t i = 0; i < nodes_per_thread; ++i) {
                Node* new_node = &node_storage[t][i];
                new_node->value = static_cast<int>(t * nodes_per_thread + i);

                Node* old_head = head.load(std::memory_order_relaxed);
                do {
                    new_node->next = old_head;
                } while (!head.compareExchangeWeak(old_head, new_node, std::memory_order_release,
                                                   std::memory_order_relaxed));
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    // Count nodes
    size_t count = 0;
    Node* current = head.load(std::memory_order_acquire);
    while (current != nullptr) {
        ++count;
        current = current->next;
    }

    EXPECT_EQ(count, num_threads * nodes_per_thread);
}
