#pragma once

#include <trlc/threadsafe/config.hpp>
#include <trlc/threadsafe/core/platform.hpp>

#include <atomic>
#include <type_traits>

namespace trlc::threadsafe::core
{

using ::std::atomic;
using ::std::is_reference_v;
using ::std::memory_order;
using ::std::memory_order_acq_rel;
using ::std::memory_order_acquire;
using ::std::memory_order_relaxed;
using ::std::memory_order_release;
using ::std::memory_order_seq_cst;

/**
 * @brief Atomic pointer wrapper with explicit memory ordering
 *
 * AtomicPtr<T> provides a type-safe wrapper around std::atomic<T*> with
 * explicit memory ordering semantics. It's designed for use in lock-free
 * data structures where precise control over memory ordering is critical.
 *
 * @tparam T Pointee type (must be a complete type)
 *
 * @par Memory Ordering Strategy
 * - Default: memory_order_seq_cst (strongest, safest)
 * - Producer-Consumer: memory_order_release/memory_order_acquire
 * - Counters only: memory_order_relaxed
 *
 * All operations document their memory ordering guarantees. When optimizing,
 * start with seq_cst and relax only after verification.
 *
 * @par Thread Safety
 * All operations are thread-safe and atomic. Multiple threads can safely
 * load, store, and perform CAS operations concurrently.
 *
 * @par Performance
 * - load/store: depends on memory order
 * - CAS: depends on contention
 * - No false sharing (use CacheAligned<AtomicPtr<T>> if needed)
 *
 * @par Example
 * @code
 * AtomicPtr<Node> head;
 *
 * // Producer: publish new node
 * Node* new_node = new Node{42, nullptr};
 * new_node->next = head.load(std::memory_order_relaxed);
 * head.store(new_node, std::memory_order_release);  // Publish
 *
 * // Consumer: read node
 * Node* node = head.load(std::memory_order_acquire);  // Synchronize
 * if (node) {
 *     process(node->value);  // Safe - synchronized
 * }
 * @endcode
 */
template<typename T>
class AtomicPtr
{
    static_assert(!is_reference_v<T>, "AtomicPtr<T>: T cannot be a reference");
    static_assert(sizeof(T*) == sizeof(atomic<T*>), "Atomic pointer size mismatch");

  public:
    // ============================================================================
    // Constructors
    // ============================================================================

    /**
     * @brief Default constructor - initializes to nullptr
     * @memory_order Not applicable (no atomic operation)
     */
    AtomicPtr() noexcept : _ptr(nullptr) {}

    /**
     * @brief Construct with initial value
     * @param ptr Initial pointer value
     * @memory_order Not applicable (no atomic operation)
     */
    explicit AtomicPtr(T* ptr) noexcept : _ptr(ptr) {}

    // Atomic types are not copyable or movable
    AtomicPtr(const AtomicPtr&) = delete;
    AtomicPtr& operator=(const AtomicPtr&) = delete;
    AtomicPtr(AtomicPtr&&) = delete;
    AtomicPtr& operator=(AtomicPtr&&) = delete;
    ~AtomicPtr() = default;

    // ============================================================================
    // Load operations
    // ============================================================================

    /**
     * @brief Atomically load pointer value
     * @param order Memory ordering constraint
     * @return Current pointer value
     *
     * @memory_order Default: seq_cst (total ordering)
     * @memory_order acquire: Synchronizes with prior release stores
     * @memory_order relaxed: No synchronization, atomicity only
     *
     * @par Correctness
     * Use acquire when loading a pointer that was published with release:
     * - Ensures all writes before the release are visible
     * - Typical for consumer in producer-consumer pattern
     */
    TRLC_NODISCARD T* load(memory_order order = memory_order_seq_cst) const noexcept
    {
        return _ptr.load(order);
    }

    /**
     * @brief Atomically load pointer value (operator overload)
     * @return Current pointer value
     * @memory_order seq_cst
     */
    TRLC_NODISCARD explicit operator T*() const noexcept { return load(); }

    // ============================================================================
    // Store operations
    // ============================================================================

    /**
     * @brief Atomically store pointer value
     * @param ptr New pointer value
     * @param order Memory ordering constraint
     *
     * @memory_order Default: seq_cst (total ordering)
     * @memory_order release: Synchronizes with subsequent acquire loads
     * @memory_order relaxed: No synchronization, atomicity only
     *
     * @par Correctness
     * Use release when publishing a pointer to data:
     * - Ensures all prior writes are visible to acquire loads
     * - Typical for producer in producer-consumer pattern
     *
     * @par Example
     * @code
     * data->value = 42;                                 // [1]
     * ptr.store(data, std::memory_order_release);       // [2] Publishes [1]
     *
     * // Other thread:
     * T* p = ptr.load(std::memory_order_acquire);       // [3] Synchronizes with [2]
     * assert(p->value == 42);  // ✅ Guaranteed visible  // [4]
     * @endcode
     */
    void store(T* ptr, memory_order order = memory_order_seq_cst) noexcept
    {
        _ptr.store(ptr, order);
    }

    /**
     * @brief Atomically store pointer value (operator overload)
     * @param ptr New pointer value
     * @return Reference to this
     * @memory_order seq_cst
     */
    AtomicPtr& operator=(T* ptr) noexcept
    {
        store(ptr);
        return *this;
    }

    // ============================================================================
    // Exchange operation
    // ============================================================================

    /**
     * @brief Atomically exchange pointer value
     * @param ptr New pointer value
     * @param order Memory ordering constraint
     * @return Previous pointer value
     *
     * @memory_order Default: seq_cst
     * @memory_order acq_rel: Both acquire and release semantics
     *
     * @par Semantics
     * Atomically replaces the pointer and returns the old value.
     * Equivalent to: old = load(); store(ptr); return old;
     * But guaranteed atomic.
     */
    TRLC_NODISCARD T* exchange(T* ptr, memory_order order = memory_order_seq_cst) noexcept
    {
        return _ptr.exchange(ptr, order);
    }

    // ============================================================================
    // Compare-and-swap operations (weak)
    // ============================================================================

    /**
     * @brief Atomically compare and swap (weak version)
     * @param expected Expected value (updated to actual value on failure)
     * @param desired Desired new value
     * @param success Memory order on success
     * @param failure Memory order on failure
     * @return true if swap succeeded, false otherwise
     *
     * @par Weak vs Strong
     * Weak CAS may spuriously fail even if expected == current.
     * Use in loops where spurious failure is acceptable (common case).
     * Typically faster than strong CAS on some architectures.
     *
     * @par Memory Ordering
     * - success: Applied if CAS succeeds (typically release or acq_rel)
     * - failure: Applied if CAS fails (typically acquire or relaxed)
     * - failure order cannot be stronger than success order
     *
     * @par Correctness
     * Lock-free stack push pattern:
     * @code
     * Node* new_node = new Node{value};
     * Node* old_head = head.load(std::memory_order_relaxed);
     * do {
     *     new_node->next = old_head;
     * } while (!head.compareExchangeWeak(
     *     old_head, new_node,
     *     std::memory_order_release,  // Publish new_node on success
     *     std::memory_order_relaxed   // No sync needed on failure
     * ));
     * @endcode
     */
    TRLC_NODISCARD bool compareExchangeWeak(T*& expected, T* desired,
                                            memory_order success = memory_order_seq_cst,
                                            memory_order failure = memory_order_seq_cst) noexcept
    {
        return _ptr.compare_exchange_weak(expected, desired, success, failure);
    }

    /**
     * @brief Compare and swap with single memory order (weak)
     * @param expected Expected value (updated on failure)
     * @param desired Desired new value
     * @param order Memory order (used for both success and failure)
     * @return true if swap succeeded
     */
    TRLC_NODISCARD bool compareExchangeWeak(T*& expected, T* desired,
                                            memory_order order = memory_order_seq_cst) noexcept
    {
        return _ptr.compare_exchange_weak(expected, desired, order);
    }

    // ============================================================================
    // Compare-and-swap operations (strong)
    // ============================================================================

    /**
     * @brief Atomically compare and swap (strong version)
     * @param expected Expected value (updated to actual value on failure)
     * @param desired Desired new value
     * @param success Memory order on success
     * @param failure Memory order on failure
     * @return true if swap succeeded, false otherwise
     *
     * @par Strong vs Weak
     * Strong CAS never spuriously fails - only fails if expected != current.
     * Use when spurious failure is unacceptable or outside a loop.
     * May be slower than weak CAS on some architectures.
     *
     * @par Use Cases
     * - Single CAS attempt (not in loop)
     * - Critical sections where retry cost is high
     * - When spurious failures must be avoided
     */
    TRLC_NODISCARD bool compareExchangeStrong(T*& expected, T* desired,
                                              memory_order success = memory_order_seq_cst,
                                              memory_order failure = memory_order_seq_cst) noexcept
    {
        return _ptr.compare_exchange_strong(expected, desired, success, failure);
    }

    /**
     * @brief Compare and swap with single memory order (strong)
     * @param expected Expected value (updated on failure)
     * @param desired Desired new value
     * @param order Memory order (used for both success and failure)
     * @return true if swap succeeded
     */
    TRLC_NODISCARD bool compareExchangeStrong(T*& expected, T* desired,
                                              memory_order order = memory_order_seq_cst) noexcept
    {
        return _ptr.compare_exchange_strong(expected, desired, order);
    }

    // ============================================================================
    // Utility methods
    // ============================================================================

    /**
     * @brief Check if pointer is null
     * @return true if pointer is null
     * @memory_order seq_cst
     */
    TRLC_NODISCARD bool isNull() const noexcept { return load() == nullptr; }

    /**
     * @brief Get reference to underlying atomic
     * @return Reference to std::atomic<T*>
     * @warning Use with caution - bypasses type safety
     */
    TRLC_NODISCARD atomic<T*>& underlying() noexcept { return _ptr; }

    /**
     * @brief Get const reference to underlying atomic
     * @return Const reference to atomic<T*>
     */
    TRLC_NODISCARD const atomic<T*>& underlying() const noexcept { return _ptr; }

  private:
    atomic<T*> _ptr;
};

}  // namespace trlc::threadsafe::core
