#include <trlc/threadsafe/core/atomic/tagged_ptr.hpp>

#include <gtest/gtest.h>

#include <thread>
#include <vector>

using namespace trlc::threadsafe::core;

// ============================================================================
// TaggedPtr Basic Tests
// ============================================================================

TEST(TaggedPtr, DefaultConstruction)
{
    TaggedPtr<int> ptr;
    EXPECT_EQ(ptr.ptr(), nullptr);
    EXPECT_EQ(ptr.tag(), 0);
    EXPECT_TRUE(ptr.isNull());
}

TEST(TaggedPtr, PointerConstruction)
{
    int value = 42;
    TaggedPtr<int> ptr(&value);
    EXPECT_EQ(ptr.ptr(), &value);
    EXPECT_EQ(ptr.tag(), 0);
    EXPECT_FALSE(ptr.isNull());
}

TEST(TaggedPtr, PointerAndTagConstruction)
{
    int value = 42;
    TaggedPtr<int> ptr(&value, 123);
    EXPECT_EQ(ptr.ptr(), &value);
    EXPECT_EQ(ptr.tag(), 123);
}

TEST(TaggedPtr, Dereference)
{
    int value = 42;
    TaggedPtr<int> ptr(&value);
    EXPECT_EQ(*ptr, 42);
}

TEST(TaggedPtr, ArrowOperator)
{
    struct Data {
        int x = 10;
        int y = 20;
    };

    Data data;
    TaggedPtr<Data> ptr(&data);
    EXPECT_EQ(ptr->x, 10);
    EXPECT_EQ(ptr->y, 20);
}

TEST(TaggedPtr, BoolConversion)
{
    TaggedPtr<int> null_ptr;
    EXPECT_FALSE(static_cast<bool>(null_ptr));

    int value = 42;
    TaggedPtr<int> valid_ptr(&value);
    EXPECT_TRUE(static_cast<bool>(valid_ptr));
}

// ============================================================================
// TaggedPtr Modification Tests
// ============================================================================

TEST(TaggedPtr, SetPtr)
{
    int value1 = 10;
    int value2 = 20;

    TaggedPtr<int> ptr(&value1, 5);
    EXPECT_EQ(ptr.ptr(), &value1);
    EXPECT_EQ(ptr.tag(), 5);

    ptr.setPtr(&value2);
    EXPECT_EQ(ptr.ptr(), &value2);
    EXPECT_EQ(ptr.tag(), 5);  // Tag unchanged
}

TEST(TaggedPtr, SetTag)
{
    int value = 42;
    TaggedPtr<int> ptr(&value, 5);

    ptr.setTag(10);
    EXPECT_EQ(ptr.ptr(), &value);
    EXPECT_EQ(ptr.tag(), 10);
}

TEST(TaggedPtr, IncrementTag)
{
    int value = 42;
    TaggedPtr<int> ptr(&value, 5);

    uint16_t new_tag = ptr.incrementTag();
    EXPECT_EQ(new_tag, 6);
    EXPECT_EQ(ptr.tag(), 6);
}

TEST(TaggedPtr, TagOverflow)
{
    int value = 42;
    TaggedPtr<int, uint8_t> ptr(&value, 255);

    ptr.incrementTag();
    EXPECT_EQ(ptr.tag(), 0);  // Wrapped around
}

TEST(TaggedPtr, WithIncrementedTag)
{
    int value = 42;
    TaggedPtr<int> ptr(&value, 5);

    TaggedPtr<int> new_ptr = ptr.withIncrementedTag();
    EXPECT_EQ(ptr.tag(), 5);  // Original unchanged
    EXPECT_EQ(new_ptr.tag(), 6);
    EXPECT_EQ(new_ptr.ptr(), &value);
}

TEST(TaggedPtr, WithTag)
{
    int value = 42;
    TaggedPtr<int> ptr(&value, 5);

    TaggedPtr<int> new_ptr = ptr.withTag(100);
    EXPECT_EQ(new_ptr.ptr(), &value);
    EXPECT_EQ(new_ptr.tag(), 100);
}

TEST(TaggedPtr, WithPtr)
{
    int value1 = 10;
    int value2 = 20;

    TaggedPtr<int> ptr(&value1, 5);
    TaggedPtr<int> new_ptr = ptr.withPtr(&value2);

    EXPECT_EQ(new_ptr.ptr(), &value2);
    EXPECT_EQ(new_ptr.tag(), 6);  // Tag incremented
}

// ============================================================================
// TaggedPtr Comparison Tests
// ============================================================================

TEST(TaggedPtr, EqualityComparison)
{
    int value = 42;
    TaggedPtr<int> ptr1(&value, 5);
    TaggedPtr<int> ptr2(&value, 5);
    TaggedPtr<int> ptr3(&value, 6);  // Different tag

    EXPECT_EQ(ptr1, ptr2);
    EXPECT_NE(ptr1, ptr3);
}

TEST(TaggedPtr, PointerComparison)
{
    int value = 42;
    TaggedPtr<int> ptr(&value, 5);

    EXPECT_EQ(ptr, &value);
    EXPECT_NE(ptr, nullptr);
}

// ============================================================================
// TaggedPtr Packing Tests
// ============================================================================

TEST(TaggedPtr, PackedRepresentation)
{
    int value = 42;
    TaggedPtr<int> ptr(&value, 123);

    uintptr_t packed = ptr.packed();
    TaggedPtr<int> restored = TaggedPtr<int>::fromPacked(packed);

    EXPECT_EQ(restored.ptr(), ptr.ptr());
    EXPECT_EQ(restored.tag(), ptr.tag());
}

// ============================================================================
// AtomicTaggedPtr Basic Tests
// ============================================================================

TEST(AtomicTaggedPtr, DefaultConstruction)
{
    AtomicTaggedPtr<int> atomic_ptr;
    TaggedPtr<int> ptr = atomic_ptr.load();
    EXPECT_EQ(ptr.ptr(), nullptr);
    EXPECT_EQ(ptr.tag(), 0);
}

TEST(AtomicTaggedPtr, InitialValue)
{
    int value = 42;
    TaggedPtr<int> initial(&value, 5);
    AtomicTaggedPtr<int> atomic_ptr(initial);

    TaggedPtr<int> loaded = atomic_ptr.load();
    EXPECT_EQ(loaded.ptr(), &value);
    EXPECT_EQ(loaded.tag(), 5);
}

TEST(AtomicTaggedPtr, LoadStore)
{
    int value1 = 10;
    int value2 = 20;

    AtomicTaggedPtr<int> atomic_ptr;

    TaggedPtr<int> ptr1(&value1, 1);
    atomic_ptr.store(ptr1);

    TaggedPtr<int> loaded = atomic_ptr.load();
    EXPECT_EQ(loaded.ptr(), &value1);
    EXPECT_EQ(loaded.tag(), 1);

    TaggedPtr<int> ptr2(&value2, 2);
    atomic_ptr.store(ptr2);

    loaded = atomic_ptr.load();
    EXPECT_EQ(loaded.ptr(), &value2);
    EXPECT_EQ(loaded.tag(), 2);
}

TEST(AtomicTaggedPtr, Exchange)
{
    int value1 = 10;
    int value2 = 20;

    TaggedPtr<int> ptr1(&value1, 1);
    AtomicTaggedPtr<int> atomic_ptr(ptr1);

    TaggedPtr<int> ptr2(&value2, 2);
    TaggedPtr<int> old = atomic_ptr.exchange(ptr2);

    EXPECT_EQ(old.ptr(), &value1);
    EXPECT_EQ(old.tag(), 1);

    TaggedPtr<int> current = atomic_ptr.load();
    EXPECT_EQ(current.ptr(), &value2);
    EXPECT_EQ(current.tag(), 2);
}

TEST(AtomicTaggedPtr, CompareExchangeWeakSuccess)
{
    int value1 = 10;
    int value2 = 20;

    TaggedPtr<int> ptr1(&value1, 1);
    AtomicTaggedPtr<int> atomic_ptr(ptr1);

    TaggedPtr<int> expected = ptr1;
    TaggedPtr<int> desired(&value2, 2);

    bool success = atomic_ptr.compareExchangeWeak(expected, desired);
    EXPECT_TRUE(success);

    TaggedPtr<int> current = atomic_ptr.load();
    EXPECT_EQ(current.ptr(), &value2);
    EXPECT_EQ(current.tag(), 2);
}

TEST(AtomicTaggedPtr, CompareExchangeWeakFailure)
{
    int value1 = 10;
    int value2 = 20;

    TaggedPtr<int> ptr1(&value1, 1);
    AtomicTaggedPtr<int> atomic_ptr(ptr1);

    TaggedPtr<int> expected(&value1, 999);  // Wrong tag
    TaggedPtr<int> desired(&value2, 2);

    bool success = atomic_ptr.compareExchangeWeak(expected, desired);
    EXPECT_FALSE(success);

    // Expected updated with actual value
    EXPECT_EQ(expected.ptr(), &value1);
    EXPECT_EQ(expected.tag(), 1);

    // Atomic ptr unchanged
    TaggedPtr<int> current = atomic_ptr.load();
    EXPECT_EQ(current.ptr(), &value1);
    EXPECT_EQ(current.tag(), 1);
}

TEST(AtomicTaggedPtr, CompareExchangeStrongSuccess)
{
    int value1 = 10;
    int value2 = 20;

    TaggedPtr<int> ptr1(&value1, 1);
    AtomicTaggedPtr<int> atomic_ptr(ptr1);

    TaggedPtr<int> expected = ptr1;
    TaggedPtr<int> desired(&value2, 2);

    bool success = atomic_ptr.compareExchangeStrong(expected, desired);
    EXPECT_TRUE(success);

    TaggedPtr<int> current = atomic_ptr.load();
    EXPECT_EQ(current.ptr(), &value2);
    EXPECT_EQ(current.tag(), 2);
}

// ============================================================================
// ABA Problem Test
// ============================================================================

TEST(AtomicTaggedPtr, ABA_Prevention)
{
    int value_a = 10;
    int value_b = 20;

    // Initial: A with tag=1
    TaggedPtr<int> ptr_a1(&value_a, 1);
    AtomicTaggedPtr<int> atomic_ptr(ptr_a1);

    // Thread 1 loads A, tag=1
    TaggedPtr<int> thread1_observed = atomic_ptr.load();

    // Thread 2: A→B (tag=2)
    TaggedPtr<int> ptr_b(&value_b, 2);
    atomic_ptr.store(ptr_b);

    // Thread 2: B→A (tag=3) - Reuse same address
    TaggedPtr<int> ptr_a2(&value_a, 3);
    atomic_ptr.store(ptr_a2);

    // Thread 1 tries CAS with old observation (A, tag=1)
    TaggedPtr<int> desired(nullptr, 99);
    bool success = atomic_ptr.compareExchangeStrong(thread1_observed, desired);

    // Should FAIL - even though pointer is same, tag differs
    EXPECT_FALSE(success);
    EXPECT_EQ(thread1_observed.ptr(), &value_a);
    EXPECT_EQ(thread1_observed.tag(), 3);
}

// ============================================================================
// Multithreaded Tests
// ============================================================================

TEST(AtomicTaggedPtr, ConcurrentPush)
{
    struct Node {
        int value;
        Node* next;
    };

    AtomicTaggedPtr<Node> head;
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

                TaggedPtr<Node> old_head = head.load(std::memory_order_relaxed);
                TaggedPtr<Node> new_head;
                do {
                    new_node->next = old_head.ptr();
                    // Increment tag to prevent ABA
                    new_head = TaggedPtr<Node>(new_node, old_head.tag() + 1);
                } while (!head.compareExchangeWeak(old_head, new_head, std::memory_order_release,
                                                   std::memory_order_relaxed));
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    // Count nodes and verify tags are increasing
    size_t count = 0;
    TaggedPtr<Node> current = head.load(std::memory_order_acquire);
    uint16_t last_tag = current.tag();

    while (current.ptr() != nullptr) {
        ++count;
        current = TaggedPtr<Node>(current.ptr()->next, 0);
    }

    EXPECT_EQ(count, num_threads * nodes_per_thread);
    EXPECT_GT(last_tag, 0);  // Tag was incremented
}
