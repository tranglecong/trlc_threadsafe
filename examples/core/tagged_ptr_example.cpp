#include <trlc/threadsafe/core/atomic/tagged_ptr.hpp>

#include <iostream>
#include <thread>
#include <vector>

using namespace trlc::threadsafe::core;

// ============================================================================
// Example 1: Basic TaggedPtr Usage
// ============================================================================

void basic_tagged_ptr()
{
    std::cout << "=== Basic TaggedPtr Usage ===\n";

    int value = 42;

    // Create tagged pointer with pointer and tag
    TaggedPtr<int> ptr(&value, 123);
    std::cout << "Pointer: " << ptr.ptr() << "\n";
    std::cout << "Value: " << *ptr << "\n";
    std::cout << "Tag: " << ptr.tag() << "\n";

    // Modify tag
    ptr.setTag(456);
    std::cout << "New tag: " << ptr.tag() << "\n";

    // Increment tag
    ptr.incrementTag();
    std::cout << "After increment: " << ptr.tag() << "\n";

    std::cout << "\n";
}

// ============================================================================
// Example 2: ABA Problem Demonstration
// ============================================================================

void aba_problem_demo()
{
    std::cout << "=== ABA Problem ===\n";

    int value_a = 10;
    int value_b = 20;

    // WITHOUT tags - ABA problem can occur
    std::cout << "Without tags (problematic):\n";
    AtomicPtr<int> plain_ptr(&value_a);

    // Thread 1 observes A
    int* observed = plain_ptr.load();
    std::cout << "  Thread 1 observes: " << *observed << "\n";

    // Thread 2: A→B→A (reusing same address)
    plain_ptr.store(&value_b);
    plain_ptr.store(&value_a);

    // Thread 1's CAS succeeds even though A was modified!
    bool success = plain_ptr.compareExchangeStrong(observed, nullptr, std::memory_order_seq_cst,
                                                   std::memory_order_seq_cst);
    std::cout << "  CAS success (dangerous!): " << success << "\n";

    // WITH tags - ABA problem prevented
    std::cout << "\nWith tags (safe):\n";
    AtomicTaggedPtr<int> tagged_ptr(TaggedPtr<int>(&value_a, 1));

    // Thread 1 observes A with tag=1
    TaggedPtr<int> observed_tagged = tagged_ptr.load();
    std::cout << "  Thread 1 observes: ptr=" << *observed_tagged.ptr()
              << ", tag=" << observed_tagged.tag() << "\n";

    // Thread 2: A→B→A with different tags
    tagged_ptr.store(TaggedPtr<int>(&value_b, 2));
    tagged_ptr.store(TaggedPtr<int>(&value_a, 3));  // Same pointer, different tag!

    // Thread 1's CAS fails - tag mismatch detected!
    TaggedPtr<int> desired(nullptr, 99);
    success = tagged_ptr.compareExchangeStrong(observed_tagged, desired);
    std::cout << "  CAS success (correctly rejected): " << success << "\n";
    std::cout << "  Actual tag was: " << observed_tagged.tag() << "\n";

    std::cout << "\n";
}

// ============================================================================
// Example 3: Lock-Free Stack with ABA Prevention
// ============================================================================

void lock_free_stack_safe()
{
    std::cout << "=== Lock-Free Stack with ABA Prevention ===\n";

    struct Node {
        int value;
        Node* next;
    };

    AtomicTaggedPtr<Node> head;

    // Push function with tag increment
    auto push = [&](Node* new_node) {
        TaggedPtr<Node> old_head = head.load(std::memory_order_relaxed);
        TaggedPtr<Node> new_head;
        do {
            new_node->next = old_head.ptr();
            // Increment tag to prevent ABA
            new_head = TaggedPtr<Node>(new_node, old_head.tag() + 1);
        } while (!head.compareExchangeWeak(old_head, new_head, std::memory_order_release,
                                           std::memory_order_relaxed));
    };

    // Pop function with tag increment
    auto pop = [&]() -> Node* {
        TaggedPtr<Node> old_head = head.load(std::memory_order_acquire);
        TaggedPtr<Node> new_head;
        while (old_head.ptr() != nullptr) {
            Node* next = old_head.ptr()->next;
            // Increment tag even on successful pop
            new_head = TaggedPtr<Node>(next, old_head.tag() + 1);
            if (head.compareExchangeWeak(old_head, new_head, std::memory_order_release,
                                         std::memory_order_acquire)) {
                return old_head.ptr();
            }
        }
        return nullptr;
    };

    // Push nodes
    std::vector<Node> nodes = {{1, nullptr}, {2, nullptr}, {3, nullptr}};
    for (auto& node : nodes) {
        push(&node);
    }

    // Check final tag
    TaggedPtr<Node> final_head = head.load();
    std::cout << "After pushes, tag = " << final_head.tag() << "\n";

    // Pop nodes
    std::cout << "Popped values: ";
    while (Node* node = pop()) {
        std::cout << node->value << " ";
    }
    std::cout << "\n";

    std::cout << "\n";
}

// ============================================================================
// Example 4: Concurrent Push Operations
// ============================================================================

void concurrent_push()
{
    std::cout << "=== Concurrent Push Operations ===\n";

    struct Node {
        int value;
        Node* next;
    };

    AtomicTaggedPtr<Node> head;

    constexpr size_t num_threads = 4;
    constexpr size_t nodes_per_thread = 25;

    std::vector<std::thread> threads;
    std::vector<std::vector<Node>> node_storage(num_threads);

    for (size_t t = 0; t < num_threads; ++t) {
        node_storage[t].resize(nodes_per_thread);
        threads.emplace_back([&, t]() {
            for (size_t i = 0; i < nodes_per_thread; ++i) {
                Node* new_node = &node_storage[t][i];
                new_node->value = static_cast<int>(t * nodes_per_thread + i);

                // Lock-free push with ABA prevention
                TaggedPtr<Node> old_head = head.load(std::memory_order_relaxed);
                TaggedPtr<Node> new_head;
                do {
                    new_node->next = old_head.ptr();
                    new_head = TaggedPtr<Node>(new_node, old_head.tag() + 1);
                } while (!head.compareExchangeWeak(old_head, new_head, std::memory_order_release,
                                                   std::memory_order_relaxed));
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    // Count nodes
    size_t count = 0;
    TaggedPtr<Node> current = head.load(std::memory_order_acquire);
    while (current.ptr() != nullptr) {
        ++count;
        current = TaggedPtr<Node>(current.ptr()->next, 0);
    }

    TaggedPtr<Node> final_head = head.load();
    std::cout << "Pushed " << count << " nodes\n";
    std::cout << "Final tag: " << final_head.tag() << "\n";
    std::cout << "Each push incremented the tag\n";

    std::cout << "\n";
}

// ============================================================================
// Example 5: Tag Overflow Handling
// ============================================================================

void tag_overflow()
{
    std::cout << "=== Tag Overflow ===\n";

    int value = 42;

    // Use uint8_t tag for quick overflow demo
    TaggedPtr<int, uint8_t> ptr(&value, 254);
    std::cout << "Initial tag: " << static_cast<int>(ptr.tag()) << "\n";

    ptr.incrementTag();
    std::cout << "After increment: " << static_cast<int>(ptr.tag()) << "\n";

    ptr.incrementTag();  // Overflow: 255 + 1 = 0
    std::cout << "After overflow: " << static_cast<int>(ptr.tag()) << "\n";

    std::cout << "Tag wraps around safely\n";

    std::cout << "\n";
}

// ============================================================================
// Main
// ============================================================================

int main()
{
    std::cout << "TaggedPtr Examples\n";
    std::cout << "==================\n\n";

    std::cout << "Platform info:\n";
    std::cout << "  Pointer bits: " << POINTER_BITS << "\n";
    std::cout << "  Tag bits: " << TAG_BITS << "\n";
    std::cout << "  Has double-word CAS: " << (HAS_DOUBLE_WORD_CAS ? "YES" : "NO") << "\n\n";

    basic_tagged_ptr();
    aba_problem_demo();
    lock_free_stack_safe();
    concurrent_push();
    tag_overflow();

    std::cout << "All examples completed successfully!\n";
    return 0;
}
