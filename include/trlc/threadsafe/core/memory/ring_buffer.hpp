#pragma once

#include <trlc/threadsafe/config.hpp>
#include <trlc/threadsafe/core/platform.hpp>

#include <cstddef>
#include <type_traits>

namespace trlc::threadsafe::core
{

/**
 * @brief Fixed-size circular buffer with power-of-2 capacity
 *
 * RingBuffer provides efficient circular indexing using bitwise AND instead of
 * modulo operations. The capacity MUST be a power of 2 for correct wrapping.
 *
 * This is the storage kernel for wait-free SPSC queues and bounded MPMC queues.
 * It does NOT provide synchronization - callers must handle thread safety.
 *
 * @tparam T Element type
 * @tparam N Capacity (MUST be power of 2)
 *
 * @par Design Rationale
 * **Why Power-of-2?**
 * - Wrapping via bitwise AND: `index & (N-1)` takes 1 cycle
 * - Modulo operation: `index % N` takes 40+ cycles on x86
 * - 40x faster indexing is critical for high-throughput queues
 *
 * **Why No Bounds Checking?**
 * - Performance: bounds checking adds branch misprediction overhead
 * - Correctness: caller (SPSCQueue) maintains size invariants
 * - Debug builds can enable assertions via TRLC_ASSERT
 *
 * @par Thread Safety
 * RingBuffer provides NO synchronization. Concurrent access requires:
 * - External synchronization (mutex), OR
 * - Lock-free protocol (atomic head/tail indices)
 *
 * @par Performance Characteristics
 * - Memory: N * sizeof(T) bytes (cache-aligned)
 * - Access: O(1) - single array indexing operation (~1ns)
 * - Wrapping: O(1) - bitwise AND operation (~1 cycle)
 *
 * @par Cache Alignment
 * Storage is aligned to CACHE_LINE_SIZE (64B x86, 128B ARM64) to:
 * - Minimize false sharing between buffer and metadata
 * - Optimize cache line utilization
 * - Improve memory access patterns
 *
 * @par Example: SPSC Queue Pattern
 * @code
 * template<typename T, size_t N>
 * class SPSCQueue {
 *     RingBuffer<T, N> _buffer;
 *     CacheAligned<atomic<size_t>> _head{0};  // Producer writes
 *     CacheAligned<atomic<size_t>> _tail{0};  // Consumer writes
 *
 * public:
 *     bool push(T value) {
 *         size_t head = _head.load(memory_order_relaxed);
 *         size_t next_head = _buffer.wrap(head + 1);
 *         size_t tail = _tail.load(memory_order_acquire);
 *
 *         if (next_head == tail) return false;  // Full
 *
 *         _buffer[head] = std::move(value);
 *         _head.store(next_head, memory_order_release);
 *         return true;
 *     }
 * };
 * @endcode
 */
template<typename T, size_t N>
class RingBuffer
{
    static_assert((N & (N - 1)) == 0, "RingBuffer capacity must be power of 2");
    static_assert(N > 0, "RingBuffer capacity must be greater than 0");

  public:
    using value_type = T;
    using size_type = size_t;
    using reference = T&;
    using const_reference = const T&;
    using pointer = T*;
    using const_pointer = const T*;

    // ========================================================================
    // Constructors
    // ========================================================================

    /**
     * @brief Default constructor - value-initializes all elements
     */
    constexpr RingBuffer() noexcept(std::is_nothrow_default_constructible_v<T>) = default;

    /**
     * @brief Deleted copy constructor - large buffer copy is expensive
     */
    RingBuffer(const RingBuffer&) = delete;

    /**
     * @brief Deleted copy assignment - large buffer copy is expensive
     */
    RingBuffer& operator=(const RingBuffer&) = delete;

    /**
     * @brief Deleted move constructor - buffer location is fixed
     */
    RingBuffer(RingBuffer&&) = delete;

    /**
     * @brief Deleted move assignment - buffer location is fixed
     */
    RingBuffer& operator=(RingBuffer&&) = delete;

    /**
     * @brief Destructor - destroys all elements
     */
    ~RingBuffer() = default;

    // ========================================================================
    // Capacity
    // ========================================================================

    /**
     * @brief Get capacity (number of elements)
     * @return N (compile-time constant)
     */
    TRLC_NODISCARD static constexpr size_type capacity() noexcept { return N; }

    /**
     * @brief Get wrapping mask (N - 1)
     * @return Bitmask for fast modulo: `index & mask()` == `index % N`
     *
     * @par Example
     * @code
     * // N = 8, mask = 7 (0b0111)
     * size_t idx = 10;
     * size_t wrapped = idx & RingBuffer<int, 8>::mask();  // wrapped = 2
     * @endcode
     */
    TRLC_NODISCARD static constexpr size_type mask() noexcept { return N - 1; }

    // ========================================================================
    // Element Access
    // ========================================================================

    /**
     * @brief Access element at wrapped index
     * @param index Unwrapped index (can be >= N)
     * @return Reference to element at `index % N`
     *
     * @warning No bounds checking in release builds
     * @warning Caller must ensure index validity
     *
     * @par Performance
     * - Wrapping: 1 cycle (bitwise AND)
     * - Array access: 1 cycle (offset calculation)
     * - Total: ~1-2ns latency
     */
    TRLC_NODISCARD reference operator[](size_type index) noexcept
    {
        // No need to check index >= 0 (size_type is unsigned)
        return _storage[index & mask()];
    }

    /**
     * @brief Access element at wrapped index (const)
     * @param index Unwrapped index (can be >= N)
     * @return Const reference to element at `index % N`
     */
    TRLC_NODISCARD const_reference operator[](size_type index) const noexcept
    {
        // No need to check index >= 0 (size_type is unsigned)
        return _storage[index & mask()];
    }

    /**
     * @brief Get pointer to underlying storage
     * @return Pointer to first element
     *
     * @warning Direct storage access bypasses wrapping logic
     * @warning Use with caution - primarily for testing/debugging
     */
    TRLC_NODISCARD pointer data() noexcept { return _storage; }

    /**
     * @brief Get pointer to underlying storage (const)
     * @return Const pointer to first element
     */
    TRLC_NODISCARD const_pointer data() const noexcept { return _storage; }

    // ========================================================================
    // Index Wrapping
    // ========================================================================

    /**
     * @brief Wrap index to valid range [0, N)
     * @param index Unwrapped index (can be any value)
     * @return Wrapped index in range [0, N)
     *
     * @par Example
     * @code
     * RingBuffer<int, 8> buf;
     * size_t idx = buf.wrap(10);   // idx = 2  (10 % 8)
     * size_t idx2 = buf.wrap(255); // idx2 = 7 (255 % 8)
     * @endcode
     *
     * @par Performance
     * This is the critical hot path operation. Bitwise AND is:
     * - 1 cycle latency on modern CPUs
     * - No pipeline stall (no branch misprediction)
     * - Contrast with modulo: 20-40 cycles + potential stall
     */
    TRLC_NODISCARD static constexpr size_type wrap(size_type index) noexcept
    {
        return index & mask();
    }

  private:
    // Cache-aligned storage to prevent false sharing with adjacent data
    alignas(CACHE_LINE_SIZE) T _storage[N]{};  // NOLINT
};

}  // namespace trlc::threadsafe::core
