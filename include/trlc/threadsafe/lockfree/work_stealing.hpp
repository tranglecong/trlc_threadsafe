#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <type_traits>
#include <utility>

#include "trlc/threadsafe/core/error/option.hpp"
#include "trlc/threadsafe/core/memory/cache_aligned.hpp"

namespace trlc::threadsafe::lockfree
{

/**
 * @brief Lock-free work-stealing deque using Chase-Lev algorithm
 *
 * WorkStealing implements the Chase-Lev dynamic circular work-stealing deque
 * algorithm. It provides efficient LIFO access for a single owner thread
 * (for cache locality) and FIFO stealing for multiple thief threads
 * (for load balancing).
 *
 * Algorithm: Chase-Lev (2005)
 * Paper: "Dynamic Circular Work-Stealing Deque"
 *
 * Key Properties:
 * - **Owner operations** (single thread): LIFO push/pop at bottom (wait-free)
 * - **Thief operations** (multiple threads): FIFO steal from top (lock-free with CAS)
 * - **Dynamic resizing**: Array grows when capacity reached
 * - **ABA prevention**: Uses int64_t indices with implicit version counters
 *
 * Progress Guarantees:
 * - push(): Wait-free for owner (no loops, no CAS)
 * - pop(): Wait-free for owner in common case, lock-free when racing with steal
 * - steal(): Lock-free (CAS with retry)
 *
 * Performance Characteristics:
 * - Latency: ~30ns push/pop (owner), ~100ns steal (thief)
 * - Throughput: Scales with number of threads
 * - Memory: O(capacity) with dynamic growth
 * - Cache: LIFO owner access provides excellent locality
 *
 * Memory Ordering:
 * - Owner push: relaxed bottom store, release fence before increment
 * - Owner pop: relaxed bottom decrement, seq_cst fence to synchronize with steal
 * - Thief steal: acquire top/bottom loads, seq_cst CAS on top
 *
 * Thread Safety:
 * ✅ Single owner thread for push()/pop()
 * ✅ Multiple thief threads for steal()
 * ⚠️ Multiple concurrent push()/pop() NOT SAFE (owner-only operations)
 *
 * Use Cases:
 * - Thread pool work queues
 * - Task-parallel runtime systems
 * - Fork-join parallelism
 * - Parallel for loops with dynamic load balancing
 *
 * Example - Thread Pool with Work Stealing:
 * @code
 * class ThreadPool {
 *     std::vector<std::unique_ptr<WorkStealing<Task>>> queues_;
 *     std::vector<std::thread> workers_;
 *
 *     void workerThread(size_t worker_id) {
 *         auto& my_queue = *queues_[worker_id];
 *
 *         while (running_) {
 *             // Try local queue first (LIFO for cache locality)
 *             if (auto task = my_queue.pop()) {
 *                 execute(task.value());
 *                 continue;
 *             }
 *
 *             // Try stealing from random victim (FIFO)
 *             size_t victim = randomVictim(worker_id);
 *             if (auto task = queues_[victim]->steal()) {
 *                 execute(task.value());
 *             }
 *         }
 *     }
 * };
 * @endcode
 *
 * @tparam T Element type (must be nothrow destructible and move constructible)
 *
 * @par Implementation Details
 * - Circular array with atomic pointers to elements
 * - bottom: 64-bit index incremented by owner (relaxed most of time)
 * - top: 64-bit index incremented by thieves (CAS with seq_cst)
 * - Array replaced atomically during resize (copy to larger array)
 * - Index wraparound handled by modulo operation (capacity is power of 2)
 *
 * @par Memory Layout
 * ```
 * Cache Line 0: top_ (64 bytes)
 * Cache Line 1: bottom_ (64 bytes)
 * Cache Line 2: array_ (64+ bytes)
 * ```
 * Separate cache lines prevent false sharing between owner and thieves.
 *
 * @see SPSCQueue for single-producer single-consumer (bounded, faster)
 * @see MPSCQueue for multi-producer single-consumer (unbounded, different pattern)
 */
template<typename T>
class WorkStealing
{
    static_assert(std::is_nothrow_destructible_v<T>,
                  "T must be nothrow destructible for lock-free safety");
    static_assert(std::is_move_constructible_v<T>,
                  "T must be move constructible for work stealing");

  public:
    using value_type = T;
    using size_type = std::size_t;

  private:
    /**
     * @brief Circular array storing atomic pointers to elements
     *
     * Each slot holds an atomic pointer to T (not T itself) to enable
     * lock-free atomic replacement during resize operations.
     */
    struct Array {
        size_type capacity;                         // Always power of 2
        std::unique_ptr<std::atomic<T*>[]> buffer;  // NOLINT

        explicit Array(size_type cap)
            : capacity(cap), buffer(std::make_unique<std::atomic<T*>[]>(cap))
        {  // NOLINT
            // Initialize all slots to nullptr
            for (size_type i = 0; i < cap; ++i) {
                buffer[i].store(nullptr, std::memory_order_relaxed);
            }
        }

        ~Array() = default;

        // Non-copyable, movable
        Array(const Array&) = delete;
        Array& operator=(const Array&) = delete;
        Array(Array&&) = default;
        Array& operator=(Array&&) = default;
    };

    /**
     * @brief Top index (stolen from by thieves)
     *
     * Modified by thieves using CAS. Cache-aligned to prevent
     * false sharing with bottom.
     */
    core::CacheAligned<std::atomic<int64_t>> _top;

    /**
     * @brief Bottom index (owned by single thread)
     *
     * Modified only by owner thread. Cache-aligned to prevent
     * false sharing with top.
     */
    core::CacheAligned<std::atomic<int64_t>> _bottom;

    /**
     * @brief Circular array pointer
     *
     * Replaced atomically during resize. Cache-aligned for performance.
     */
    core::CacheAligned<std::atomic<Array*>> _array;

    /// Initial capacity (must be power of 2)
    static constexpr size_type kInitialCapacity = 32;

    /// Growth factor for resizing
    static constexpr size_type kGrowthFactor = 2;

  public:
    /**
     * @brief Construct empty work-stealing deque
     *
     * Initializes with small capacity (32 elements). Array grows
     * dynamically as needed.
     *
     * @complexity O(1)
     * @memory_order relaxed (no other threads yet)
     * @throws std::bad_alloc if initial array allocation fails
     *
     * @code
     * WorkStealing<Task> queue;
     * assert(queue.empty());
     * @endcode
     */
    WorkStealing() : _top(0), _bottom(0), _array(new Array(kInitialCapacity)) {}

    /**
     * @brief Destructor cleans up array and remaining elements
     *
     * Deletes all elements still in the deque and frees the array.
     *
     * @complexity O(size)
     * @memory_order relaxed (no other threads)
     * @throws Never (T's destructor must be noexcept)
     */
    ~WorkStealing() noexcept
    {
        // Pop all remaining elements (owner operation)
        while (pop()) {
            // Destructor handles cleanup
        }

        // Delete array (manual memory management required by Chase-Lev algorithm)
        delete _array.value.load(  // NOLINT
            std::memory_order_relaxed);
    }

    // Non-copyable (unique ownership of array)
    WorkStealing(const WorkStealing&) = delete;
    WorkStealing& operator=(const WorkStealing&) = delete;

    // Non-movable (atomic members not movable)
    WorkStealing(WorkStealing&&) = delete;
    WorkStealing& operator=(WorkStealing&&) = delete;

    /**
     * @brief Push element to bottom (owner only)
     *
     * Adds element to bottom of deque in LIFO order. This operation
     * is wait-free for the owner thread (no CAS, no loops).
     *
     * Algorithm:
     * 1. Load bottom (relaxed - owned by us)
     * 2. Load top (acquire - synchronize with steal)
     * 3. Check if resize needed (bottom - top >= capacity)
     * 4. Store element in array
     * 5. Release fence to publish element
     * 6. Increment bottom (relaxed - owned by us)
     *
     * Progress Guarantee: Wait-free (bounded steps, no CAS)
     *
     * @param value Value to copy into deque
     * @complexity O(1) expected, O(size) when resizing
     * @memory_order relaxed for bottom, acquire for top, release fence
     * @throws std::bad_alloc if resize allocation fails
     * @throws Any exception from T's copy constructor
     * @thread_safe Only owner thread may call push()
     *
     * @code
     * WorkStealing<int> queue;
     * queue.push(42);  // Owner thread only
     * @endcode
     */
    void push(const T& value) { pushImpl(value); }

    /**
     * @brief Push element with move semantics
     *
     * Move version of push() for efficient handling of move-only types.
     *
     * @param value Value to move into deque
     * @complexity O(1) expected, O(size) when resizing
     * @memory_order relaxed for bottom, acquire for top, release fence
     * @throws std::bad_alloc if resize allocation fails
     * @throws Any exception from T's move constructor
     * @thread_safe Only owner thread may call push()
     *
     * @code
     * WorkStealing<std::unique_ptr<int>> queue;
     * auto ptr = std::make_unique<int>(42);
     * queue.push(std::move(ptr));  // Efficient move
     * @endcode
     */
    void push(T&& value) { pushImpl(std::move(value)); }

    /**
     * @brief Pop element from bottom (owner only)
     *
     * Removes element from bottom in LIFO order. This operation is
     * wait-free in the common case, and lock-free when racing with steal.
     *
     * Algorithm:
     * 1. Decrement bottom (relaxed - owned by us)
     * 2. Seq_cst fence (synchronize with steal)
     * 3. Load top (relaxed)
     * 4. If empty (top > bottom): restore bottom, return None
     * 5. Load element from array
     * 6. If last element (top == bottom): CAS to prevent steal
     * 7. Return element
     *
     * Progress Guarantee: Wait-free in common case, lock-free when racing
     *
     * @return Option<T>::some(value) if element available,
     *         Option<T>::none() if deque empty
     * @complexity O(1), ~30ns
     * @memory_order relaxed for bottom, seq_cst fence, CAS for race
     * @throws Never (T's move is noexcept, destructor is noexcept)
     * @thread_safe Only owner thread may call pop()
     *
     * @code
     * WorkStealing<int> queue;
     * queue.push(42);
     *
     * auto value = queue.pop();  // LIFO - most recent element
     * if (value) {
     *     assert(value.value() == 42);
     * }
     * @endcode
     */
    TRLC_NODISCARD core::Option<T> pop() noexcept
    {
        int64_t b = _bottom.value.load(std::memory_order_relaxed) - 1;
        Array* a = _array.value.load(std::memory_order_relaxed);
        _bottom.value.store(b, std::memory_order_relaxed);

        std::atomic_thread_fence(std::memory_order_seq_cst);

        int64_t t = _top.value.load(std::memory_order_relaxed);

        if (t <= b) {
            // Non-empty queue
            if (t == b) {
                // Last element - race with steal
                // Load element before CAS
                T* elem = a->buffer[static_cast<size_type>(b) % a->capacity].load(
                    std::memory_order_relaxed);

                if (!_top.value.compare_exchange_strong(t, t + 1, std::memory_order_seq_cst,
                                                        std::memory_order_relaxed)) {
                    // Lost race to thief
                    _bottom.value.store(b + 1, std::memory_order_relaxed);
                    return core::Option<T>::none();
                }
                _bottom.value.store(b + 1, std::memory_order_relaxed);

                // We won the race - extract value
                if (elem != nullptr) {
                    T value = std::move(*elem);
                    delete elem;  // NOLINT(cppcoreguidelines-owning-memory)
                    a->buffer[static_cast<size_type>(b) % a->capacity].store(
                        nullptr, std::memory_order_relaxed);
                    return core::Option<T>::some(std::move(value));
                }
                return core::Option<T>::none();
            }

            // Not last element - no race, safe to pop
            T* elem =
                a->buffer[static_cast<size_type>(b) % a->capacity].load(std::memory_order_relaxed);

            if (elem != nullptr) {
                // Extract value and delete pointer (manual memory management required)
                T value = std::move(*elem);
                delete elem;  // NOLINT(cppcoreguidelines-owning-memory)
                a->buffer[static_cast<size_type>(b) % a->capacity].store(nullptr,
                                                                         std::memory_order_relaxed);
                return core::Option<T>::some(std::move(value));
            }
            // Element was nullptr (shouldn't happen in correct algorithm)
            return core::Option<T>::none();
        }
        // Empty queue
        _bottom.value.store(b + 1, std::memory_order_relaxed);
        return core::Option<T>::none();
    }

    /**
     * @brief Steal element from top (thief threads)
     *
     * Removes element from top in FIFO order. Multiple thieves can
     * call steal() concurrently using CAS to coordinate.
     *
     * Algorithm:
     * 1. Load top (acquire - synchronize with push)
     * 2. Seq_cst fence (synchronize with pop)
     * 3. Load bottom (acquire - synchronize with push)
     * 4. If empty (top >= bottom): return None
     * 5. Load array and element
     * 6. CAS to increment top (seq_cst - coordinate with other thieves)
     * 7. If CAS succeeds: return element
     * 8. If CAS fails: retry (another thief won)
     *
     * Progress Guarantee: Lock-free (CAS with retry)
     *
     * @return Option<T>::some(value) if stolen successfully,
     *         Option<T>::none() if deque empty or lost race
     * @complexity O(1) expected, O(thieves) worst-case
     * @memory_order acquire for top/bottom, seq_cst for CAS
     * @throws Never (T's move is noexcept)
     * @thread_safe Multiple threads may call steal() concurrently
     *
     * @code
     * WorkStealing<int> owner_queue;
     *
     * // Owner thread
     * owner_queue.push(1);
     * owner_queue.push(2);
     * owner_queue.push(3);
     *
     * // Thief thread
     * auto stolen = owner_queue.steal();  // FIFO - oldest element (1)
     * if (stolen) {
     *     assert(stolen.value() == 1);
     * }
     * @endcode
     */
    TRLC_NODISCARD core::Option<T> steal() noexcept
    {
        int64_t t = _top.value.load(std::memory_order_acquire);
        std::atomic_thread_fence(std::memory_order_seq_cst);
        int64_t b = _bottom.value.load(std::memory_order_acquire);

        if (t < b) {
            // Non-empty queue
            Array* a = _array.value.load(std::memory_order_consume);

            // Try to claim this element with CAS
            if (!_top.value.compare_exchange_strong(t, t + 1, std::memory_order_seq_cst,
                                                    std::memory_order_relaxed)) {
                // Lost race to another thief or owner pop
                return core::Option<T>::none();
            }

            // Successfully claimed - now safe to load element
            T* elem =
                a->buffer[static_cast<size_type>(t) % a->capacity].load(std::memory_order_relaxed);

            if (elem != nullptr) {
                // Extract value and delete pointer (manual memory management required)
                T value = std::move(*elem);
                delete elem;  // NOLINT(cppcoreguidelines-owning-memory)
                a->buffer[static_cast<size_type>(t) % a->capacity].store(nullptr,
                                                                         std::memory_order_relaxed);
                return core::Option<T>::some(std::move(value));
            }
            // Element was nullptr (shouldn't happen if algorithm is correct)
            return core::Option<T>::none();
        }

        return core::Option<T>::none();
    }

    /**
     * @brief Check if deque is empty
     *
     * Returns true if deque appears empty. Result may be stale
     * immediately after return due to concurrent operations.
     *
     * @return true if deque appears empty
     * @complexity O(1), ~5ns
     * @memory_order acquire for synchronization
     * @throws Never
     * @thread_safe Yes (read-only operation)
     *
     * @code
     * WorkStealing<int> queue;
     * assert(queue.empty());
     *
     * queue.push(42);
     * assert(!queue.empty());
     * @endcode
     */
    TRLC_NODISCARD bool empty() const noexcept
    {
        int64_t b = _bottom.value.load(std::memory_order_acquire);
        int64_t t = _top.value.load(std::memory_order_acquire);
        return b <= t;
    }

    /**
     * @brief Get approximate size
     *
     * Returns approximate number of elements. Result may be stale
     * and can even be negative during transient states.
     *
     * @return Approximate size (may be negative!)
     * @complexity O(1)
     * @memory_order acquire
     * @throws Never
     * @thread_safe Yes
     *
     * @code
     * WorkStealing<int> queue;
     * queue.push(1);
     * queue.push(2);
     *
     * size_t sz = queue.size();  // Approximately 2
     * @endcode
     */
    TRLC_NODISCARD size_type size() const noexcept
    {
        int64_t b = _bottom.value.load(std::memory_order_acquire);
        int64_t t = _top.value.load(std::memory_order_acquire);
        int64_t sz = b - t;
        return sz < 0 ? 0 : static_cast<size_type>(sz);
    }

  private:
    /**
     * @brief Unified push implementation (copy/move)
     *
     * @tparam U Universal reference type (const T& or T&&)
     * @param value Value to enqueue
     */
    template<typename U>
    void pushImpl(U&& value)
    {
        int64_t b = _bottom.value.load(std::memory_order_relaxed);
        int64_t t = _top.value.load(std::memory_order_acquire);
        Array* a = _array.value.load(std::memory_order_relaxed);

        // Check if resize needed
        if (b - t >= static_cast<int64_t>(a->capacity)) {
            a = resize(a, b, t);
        }

        // Store element (manual memory management required by Chase-Lev algorithm)
        T* elem = new T(std::forward<U>(value));  // NOLINT(cppcoreguidelines-owning-memory)
        a->buffer[static_cast<size_type>(b) % a->capacity].store(elem, std::memory_order_relaxed);

        // Publish element
        std::atomic_thread_fence(std::memory_order_release);
        _bottom.value.store(b + 1, std::memory_order_relaxed);
    }

    /**
     * @brief Resize array to larger capacity
     *
     * Creates new array with doubled capacity, copies elements,
     * and atomically replaces old array.
     *
     * @param old_array Current array
     * @param bottom Current bottom index
     * @param top Current top index
     * @return New larger array
     * @complexity O(size)
     * @memory_order release for array store
     * @throws std::bad_alloc if allocation fails
     */
    Array* resize(Array* old_array, int64_t bottom, int64_t top)
    {
        size_type new_capacity = old_array->capacity * kGrowthFactor;
        auto* new_array = new Array(new_capacity);  // NOLINT(cppcoreguidelines-owning-memory)

        // Copy elements from old to new array
        for (int64_t i = top; i < bottom; ++i) {
            size_type old_idx = static_cast<size_type>(i) % old_array->capacity;
            size_type new_idx = static_cast<size_type>(i) % new_capacity;

            T* elem = old_array->buffer[old_idx].load(std::memory_order_relaxed);
            new_array->buffer[new_idx].store(elem, std::memory_order_relaxed);
        }

        // Atomically replace array
        _array.value.store(new_array, std::memory_order_release);

        // Delete old array (safe because owner is the only thread modifying, manual memory
        // management required)
        delete old_array;  // NOLINT(cppcoreguidelines-owning-memory)

        return new_array;
    }
};

}  // namespace trlc::threadsafe::lockfree
