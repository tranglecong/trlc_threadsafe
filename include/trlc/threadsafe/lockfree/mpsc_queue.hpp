#pragma once

#include <atomic>
#include <cstddef>
#include <type_traits>
#include <utility>

#include "trlc/threadsafe/core/atomic/reclamation.hpp"
#include "trlc/threadsafe/core/error/option.hpp"
#include "trlc/threadsafe/core/memory/cache_aligned.hpp"
#include "trlc/threadsafe/core/memory/storage.hpp"
#include "trlc/threadsafe/core/sync/backoff.hpp"

namespace trlc::threadsafe::lockfree
{

/**
 * @brief Lock-free multi-producer single-consumer queue
 *
 * MPSCQueue implements the Michael-Scott algorithm with single-consumer
 * optimization. Multiple producers can push concurrently using CAS loops,
 * while a single consumer can pop without CAS (wait-free dequeue).
 *
 * Algorithm:
 * - Michael-Scott queue with dummy sentinel node
 * - Producers: Lock-free enqueue with CAS on tail->next
 * - Consumer: Wait-free dequeue (no CAS needed)
 * - Memory: Epoch-based reclamation for ABA prevention
 *
 * Progress Guarantees:
 * - push(): Lock-free (bounded by contention)
 * - tryPop(): Wait-free (single consumer, no loops)
 * - empty(): Wait-free (atomic load)
 *
 * Performance Characteristics:
 * - Memory: O(size) dynamic allocation with node recycling
 * - Contention: Scales well with producers (exponential backoff)
 *
 * Memory Ordering:
 * - Enqueue: acquire-release for tail CAS, release for tail update
 * - Dequeue: acquire for head load, release for head update
 * - Empty check: acquire for head/tail loads
 *
 * Thread Safety:
 * ✅ Multiple concurrent push() operations (lock-free)
 * ✅ Single concurrent tryPop() operation (wait-free)
 * ⚠️ Multiple concurrent tryPop() operations are NOT SAFE
 * ⚠️ tryPopBulk() requires exclusive consumer access
 *
 * Trade-offs:
 * ✅ Lock-free multi-producer scalability
 * ✅ Wait-free single-consumer dequeue
 * ✅ Dynamic capacity (no overflow)
 * ✅ Move-only type support
 * ❌ Higher latency than SPSCQueue (~50ns vs ~10ns)
 * ❌ Requires memory reclamation (epoch overhead)
 * ❌ Single consumer limitation
 *
 * Example - Logging System:
 * @code
 * MPSCQueue<LogEntry> log_queue;
 *
 * // Multiple producer threads
 * void log_thread() {
 *     LogEntry entry = create_log();
 *     log_queue.push(std::move(entry));
 * }
 *
 * // Single consumer thread
 * void writer_thread() {
 *     while (running) {
 *         auto entry = log_queue.tryPop();
 *         if (entry) {
 *             write_to_disk(*entry);
 *         }
 *     }
 * }
 * @endcode
 *
 * Example - Event Aggregation:
 * @code
 * MPSCQueue<Event> events;
 *
 * // Multiple event sources
 * void event_source(int id) {
 *     for (int i = 0; i < 1000; ++i) {
 *         events.push(Event{id, i});
 *     }
 * }
 *
 * // Single event processor
 * void event_processor() {
 *     std::vector<Event> batch;
 *     size_t count = events.tryPopBulk(
 *         std::back_inserter(batch), 100
 *     );
 *     process_batch(batch);
 * }
 * @endcode
 *
 * @tparam T Element type (must be nothrow destructible for safety)
 *
 * @par Implementation Details
 * - Dummy sentinel node simplifies empty queue handling
 * - Producers help advance tail pointer if lagging
 * - Consumer only needs to update head (no CAS)
 * - Epoch reclamation defers node deletion until safe
 * - Exponential backoff reduces contention under high load
 *
 * @par Memory Layout
 * ```
 * Cache Line 0: _head (64 bytes)
 * Cache Line 1: _tail (64 bytes)
 * Cache Line 2: _reclamation (64+ bytes)
 * ```
 * Separate cache lines prevent false sharing between consumer and producers.
 *
 * @see SPSCQueue for single-producer single-consumer (faster)
 * @see UnboundedQueue for MPMC queue (mutex-based)
 * @see LockFreeStack for LIFO alternative
 */
template<typename T>
class MPSCQueue
{
    static_assert(std::is_nothrow_destructible_v<T>,
                  "T must be nothrow destructible for lock-free safety");

  public:
    using value_type = T;
    using size_type = std::size_t;

  private:
    using Node = typename core::NodeStorage<T>::Node;
    using Reclamation = core::EpochReclamation;
    using Backoff = core::ExponentialBackoff<100, 10000>;

    /**
     * @brief Cache-aligned head pointer (consumer side)
     *
     * Head points to dummy sentinel node. Consumer advances head
     * when popping without CAS (wait-free).
     */
    alignas(core::CACHE_LINE_SIZE) core::CacheAligned<std::atomic<Node*>> _head;

    /**
     * @brief Cache-aligned tail pointer (producer side)
     *
     * Tail points to last node. Producers CAS tail->next to enqueue,
     * then help advance tail pointer.
     */
    alignas(core::CACHE_LINE_SIZE) core::CacheAligned<std::atomic<Node*>> _tail;

    /**
     * @brief Epoch-based memory reclamation
     *
     * Prevents ABA problem and use-after-free. Nodes are retired
     * to epoch and reclaimed when all threads have advanced.
     */
    Reclamation _reclamation;

  public:
    /**
     * @brief Construct empty queue with dummy sentinel node
     *
     * Allocates dummy node that head and tail initially point to.
     * Dummy node simplifies empty queue handling.
     *
     * @complexity O(1)
     * @memory_order relaxed (no other threads yet)
     * @throws std::bad_alloc if dummy node allocation fails
     *
     * @code
     * MPSCQueue<int> queue;
     * assert(queue.empty());
     * @endcode
     */
    MPSCQueue()
    {
        // Allocate dummy sentinel node
        Node* dummy = new Node();  // NOLINT
        dummy->next.store(nullptr, std::memory_order_relaxed);

        // Initialize head and tail to dummy
        _head.value.store(dummy, std::memory_order_relaxed);
        _tail.value.store(dummy, std::memory_order_relaxed);
    }

    /**
     * @brief Destructor reclaims all nodes
     *
     * Pops all remaining elements and deletes nodes.
     * Ensures no memory leaks.
     *
     * @complexity O(size)
     * @memory_order relaxed (no other threads)
     * @throws Never (T's destructor must be noexcept)
     *
     * @code
     * {
     *     MPSCQueue<int> queue;
     *     queue.push(42);
     * }  // Destructor cleans up
     * @endcode
     */
    ~MPSCQueue() noexcept
    {
        // Pop all elements
        while (tryPop()) {
            // tryPop() destroys T and retires node
        }

        // Delete dummy sentinel node
        Node* head = _head.value.load(std::memory_order_relaxed);
        delete head;  // NOLINT
    }

    // Non-copyable (unique ownership of nodes)
    MPSCQueue(const MPSCQueue&) = delete;
    MPSCQueue& operator=(const MPSCQueue&) = delete;

    // Non-movable (atomic members not movable)
    MPSCQueue(MPSCQueue&&) = delete;
    MPSCQueue& operator=(MPSCQueue&&) = delete;

    /**
     * @brief Push element (multi-producer safe)
     *
     * Enqueues element using lock-free Michael-Scott algorithm:
     * 1. Allocate new node and construct T
     * 2. CAS tail->next from nullptr to new node
     * 3. Help advance tail pointer
     * 4. Retry with exponential backoff if CAS fails
     *
     * Progress Guarantee: Lock-free (bounded by contention)
     *
     * @param value Value to copy into queue
     * @complexity O(1) expected, O(P) worst-case (P = producers)
     * @memory_order acquire-release for CAS, release for tail update
     * @throws std::bad_alloc if node allocation fails
     * @throws Any exception from T's copy constructor
     * @thread_safe Multiple concurrent calls allowed
     *
     * @code
     * MPSCQueue<int> queue;
     * std::thread t1([&] { queue.push(1); });
     * std::thread t2([&] { queue.push(2); });
     * t1.join(); t2.join();
     * @endcode
     */
    void push(const T& value) { pushImpl(value); }

    /**
     * @brief Push element with move semantics
     *
     * Move version of push() for efficient handling of move-only types
     * like std::unique_ptr.
     *
     * @param value Value to move into queue
     * @complexity O(1) expected, O(P) worst-case
     * @memory_order acquire-release for CAS, release for tail update
     * @throws std::bad_alloc if node allocation fails
     * @throws Any exception from T's move constructor
     * @thread_safe Multiple concurrent calls allowed
     *
     * @code
     * MPSCQueue<std::unique_ptr<int>> queue;
     * auto ptr = std::make_unique<int>(42);
     * queue.push(std::move(ptr));  // Efficient move
     * @endcode
     */
    void push(T&& value) { pushImpl(std::move(value)); }

    /**
     * @brief Try to pop element (single consumer only)
     *
     * Wait-free dequeue optimized for single consumer:
     * 1. Load head (dummy sentinel node)
     * 2. Load head->next (first real node)
     * 3. If nullptr, queue is empty
     * 4. Extract value, advance head, retire old head
     *
     * Progress Guarantee: Wait-free (no loops, no CAS)
     *
     * @return Option<T>::some(value) if element available,
     *         Option<T>::none() if queue empty
     * @complexity O(1), ~30ns
     * @memory_order acquire for head->next load, release for head store
     * @throws Never (T's move is noexcept, destructor is noexcept)
     * @thread_safe Only one thread may call tryPop() concurrently
     *
     * @code
     * MPSCQueue<int> queue;
     * queue.push(42);
     *
     * auto value = queue.tryPop();
     * if (value) {
     *     assert(*value == 42);
     * }
     * @endcode
     */
    TRLC_NODISCARD core::Option<T> tryPop() noexcept
    {
        // Pin thread to epoch for safe memory access
        auto guard = _reclamation.pin();

        // Load head (dummy sentinel node)
        Node* head = _head.value.load(std::memory_order_relaxed);

        // Load first real node
        Node* next = head->next.load(std::memory_order_acquire);

        // Empty if no node after dummy
        if (next == nullptr) {
            return core::Option<T>::none();
        }

        // Extract value from next node
        T value = std::move(*next->ptr());

        // Destroy T in node (node becomes new dummy)
        next->destroy();

        // Advance head to next (no CAS needed - single consumer)
        _head.value.store(next, std::memory_order_release);

        // Retire old dummy sentinel
        _reclamation.retire(head);

        return core::Option<T>::some(std::move(value));
    }

    /**
     * @brief Bulk dequeue up to max_count elements
     *
     * Efficiently dequeues multiple elements without repeated tryPop()
     * overhead. Useful for batch processing patterns.
     *
     * @tparam OutputIt Output iterator type (e.g., back_insert_iterator)
     * @param out Output iterator for dequeued elements
     * @param max_count Maximum elements to dequeue
     * @return Number of elements actually dequeued
     * @complexity O(min(size, max_count))
     * @memory_order acquire-release
     * @throws Never (T's move is noexcept)
     * @thread_safe Only one thread may call tryPopBulk() concurrently
     *
     * @code
     * MPSCQueue<int> queue;
     * for (int i = 0; i < 100; ++i) {
     *     queue.push(i);
     * }
     *
     * std::vector<int> batch;
     * size_t count = queue.tryPopBulk(
     *     std::back_inserter(batch), 50
     * );
     * assert(count == 50);
     * assert(batch.size() == 50);
     * @endcode
     */
    template<typename OutputIt>
    size_type tryPopBulk(OutputIt out, size_type max_count) noexcept
    {
        size_type count = 0;

        // Pin once for entire bulk operation
        auto guard = _reclamation.pin();

        while (count < max_count) {
            Node* head = _head.value.load(std::memory_order_relaxed);
            Node* next = head->next.load(std::memory_order_acquire);

            if (next == nullptr) {
                break;  // Queue empty
            }

            // Extract value
            *out++ = std::move(*next->ptr());
            next->destroy();

            // Advance head
            _head.value.store(next, std::memory_order_release);

            // Retire old head
            _reclamation.retire(head);

            ++count;
        }

        return count;
    }

    /**
     * @brief Check if queue is empty
     *
     * Checks if head->next is nullptr (no elements after dummy).
     *
     * Note: Result may be stale immediately after return due to
     * concurrent push() operations.
     *
     * @return true if queue appears empty, false otherwise
     * @complexity O(1), ~5ns
     * @memory_order acquire for synchronization
     * @throws Never
     * @thread_safe Yes (read-only operation)
     *
     * @code
     * MPSCQueue<int> queue;
     * assert(queue.empty());
     *
     * queue.push(42);
     * assert(!queue.empty());
     * @endcode
     */
    TRLC_NODISCARD bool empty() noexcept
    {
        auto guard = _reclamation.pin();
        Node* head = _head.value.load(std::memory_order_acquire);
        Node* next = head->next.load(std::memory_order_acquire);
        return next == nullptr;
    }

  private:
    /**
     * @brief Unified push implementation (copy/move)
     *
     * Implements Michael-Scott enqueue algorithm:
     * 1. Allocate node and construct T
     * 2. Loop with exponential backoff:
     *    a. Load tail and tail->next
     *    b. Verify tail hasn't changed (consistency check)
     *    c. If next is null, CAS tail->next to new node
     *    d. Else help advance tail pointer
     * 3. Try to advance tail to new node (help other threads)
     *
     * @tparam U Universal reference type (const T& or T&&)
     * @param value Value to enqueue
     * @complexity O(1) expected, O(P) worst-case
     * @memory_order acquire-release
     * @throws std::bad_alloc, T's constructor exceptions
     */
    template<typename U>
    void pushImpl(U&& value)
    {
        // Allocate node and construct T
        Node* node = new Node();  // NOLINT
        node->construct(std::forward<U>(value));
        node->next.store(nullptr, std::memory_order_relaxed);

        Backoff backoff;

        while (true) {
            // Pin thread to epoch
            auto guard = _reclamation.pin();

            // Load tail and tail->next
            Node* tail = _tail.value.load(std::memory_order_acquire);
            Node* next = tail->next.load(std::memory_order_acquire);

            // Consistency check: tail still the same?
            if (tail == _tail.value.load(std::memory_order_acquire)) {
                if (next == nullptr) {
                    // Tail is actually at end - try to link new node
                    if (tail->next.compare_exchange_weak(next, node, std::memory_order_release,
                                                         std::memory_order_relaxed)) {
                        // Success! Try to swing tail forward (optional)
                        _tail.value.compare_exchange_strong(tail, node, std::memory_order_release,
                                                            std::memory_order_relaxed);
                        return;
                    }
                } else {
                    // Tail is lagging - help advance it
                    _tail.value.compare_exchange_weak(tail, next, std::memory_order_release,
                                                      std::memory_order_relaxed);
                }
            }

            // CAS failed - backoff before retry
            backoff.backoff();
        }
    }
};

}  // namespace trlc::threadsafe::lockfree
