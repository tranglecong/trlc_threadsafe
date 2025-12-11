#pragma once

#include <trlc/threadsafe/config.hpp>
#include <trlc/threadsafe/core/platform.hpp>

#include <type_traits>
#include <utility>

namespace trlc::threadsafe::core
{

// Bring std names into scope to avoid qualification issues
// Import std names with global scope
using ::std::enable_if_t;
using ::std::is_constructible_v;
using ::std::is_nothrow_constructible_v;
using ::std::is_nothrow_move_assignable_v;
using ::std::is_nothrow_move_constructible_v;
using ::std::is_reference_v;

/**
 * @brief Cache-aligned wrapper to prevent false sharing
 *
 * CacheAligned<T> ensures that the wrapped value is aligned to a cache line
 * boundary, preventing false sharing between data accessed by different threads.
 *
 * False sharing occurs when multiple threads access different data that reside
 * on the same cache line, causing unnecessary cache coherence traffic.
 *
 * @tparam T Type to wrap (must be movable or copyable)
 *
 * @par Memory Layout
 * The wrapped value is aligned to CACHE_LINE_SIZE (64 or 128 bytes depending
 * on platform). No explicit padding is added - the alignment ensures proper
 * spacing.
 *
 * @par Thread Safety
 * CacheAligned itself provides no synchronization. It only prevents false
 * sharing. The wrapped type must provide its own thread safety if needed.
 *
 * @par Performance Impact
 * - Eliminates false sharing (can improve performance 10-100x in high contention)
 * - Increases memory usage (each instance uses at least CACHE_LINE_SIZE bytes)
 * - No runtime overhead (zero-cost abstraction)
 *
 * @par Example
 * @code
 * // ❌ False sharing - both on same cache line
 * struct Counters {
 *     std::atomic<size_t> producer_count;
 *     std::atomic<size_t> consumer_count;
 * };
 *
 * // ✅ No false sharing - separate cache lines
 * struct Counters {
 *     CacheAligned<std::atomic<size_t>> producer_count;
 *     CacheAligned<std::atomic<size_t>> consumer_count;
 * };
 * @endcode
 */
template<typename T>
struct alignas(CACHE_LINE_SIZE) CacheAligned {
    static_assert(!is_reference_v<T>, "CacheAligned<T>: T cannot be a reference");

    /// The wrapped value
    T value;

    // ============================================================================
    // Constructors
    // ============================================================================

    /**
     * @brief Default constructor
     * Default-constructs the wrapped value
     */
    CacheAligned() = default;

    /**
     * @brief Copy constructor
     * @param val Value to copy
     */
    explicit CacheAligned(const T& val) : value(val) {}

    /**
     * @brief Move constructor
     * @param val Value to move
     */
    explicit CacheAligned(T&& val) noexcept(is_nothrow_move_constructible_v<T>)
        : value(::std::move(val))
    {
    }

    /**
     * @brief Perfect forwarding constructor
     * @tparam Args Argument types
     * @param args Arguments to forward to T's constructor
     */
    template<typename... Args, typename = enable_if_t<is_constructible_v<T, Args...>>>
    explicit CacheAligned(Args&&... args) noexcept(is_nothrow_constructible_v<T, Args...>)
        : value(::std::forward<Args>(args)...)
    {
    }

    // ============================================================================
    // Assignment operators
    // ============================================================================

    /**
     * @brief Copy assignment
     * @param val Value to copy
     * @return Reference to this
     */
    CacheAligned& operator=(const T& val)
    {
        value = val;
        return *this;
    }

    /**
     * @brief Move assignment
     * @param val Value to move
     * @return Reference to this
     */
    CacheAligned& operator=(T&& val) noexcept(is_nothrow_move_assignable_v<T>)
    {
        value = ::std::move(val);
        return *this;
    }

    // ============================================================================
    // Conversion operators
    // ============================================================================

    /**
     * @brief Implicit conversion to T&
     * @return Reference to wrapped value
     */
    TRLC_NODISCARD explicit operator T&() noexcept
    {  // NOLINT(google-explicit-constructor)
        return value;
    }

    /**
     * @brief Implicit conversion to const T&
     * @return Const reference to wrapped value
     */
    TRLC_NODISCARD explicit operator const T&() const noexcept
    {  // NOLINT(google-explicit-constructor)
        return value;
    }

    /**
     * @brief Dereference operator
     * @return Reference to wrapped value
     */
    TRLC_NODISCARD T& operator*() noexcept { return value; }

    /**
     * @brief Dereference operator (const)
     * @return Const reference to wrapped value
     */
    TRLC_NODISCARD const T& operator*() const noexcept { return value; }

    /**
     * @brief Arrow operator for accessing members
     * @return Pointer to wrapped value
     */
    TRLC_NODISCARD T* operator->() noexcept { return &value; }

    /**
     * @brief Arrow operator for accessing members (const)
     * @return Const pointer to wrapped value
     */
    TRLC_NODISCARD const T* operator->() const noexcept { return &value; }
};

/**
 * @brief Padding to prevent false sharing
 *
 * Use this when you need explicit padding between fields without wrapping
 * the entire type in CacheAligned.
 *
 * @tparam Bytes Number of padding bytes (default: CACHE_LINE_SIZE)
 *
 * @par Example
 * @code
 * struct Node {
 *     T data;
 *     CachelinePad<> pad;  // Ensure next field is on new cache line
 *     std::atomic<Node*> next;
 * };
 * @endcode
 */
template<size_t Bytes = CACHE_LINE_SIZE>
struct CachelinePad {
    char _padding[Bytes];  // NOLINT
};

}  // namespace trlc::threadsafe::core
