#pragma once

#include <thread>

#include "trlc/threadsafe/config.hpp"
#include "trlc/threadsafe/core/platform.hpp"

namespace trlc::threadsafe::core
{

/**
 * @brief No backoff - spin continuously
 *
 * Best for:
 * - Very low contention
 * - Real-time systems where latency is critical
 * - Short critical sections (< 100ns)
 *
 * Worst for:
 * - High contention (wastes CPU)
 * - Power-sensitive applications
 * - Long critical sections
 *
 * @code
 * NoBackoff backoff;
 * while (!cas_operation()) {
 *     backoff.backoff();  // Just CPU pause, no actual wait
 * }
 * @endcode
 */
class NoBackoff
{
  public:
    /**
     * @brief Execute minimal backoff (CPU pause only)
     * @complexity O(1), ~1 cycle
     */
    static void backoff() { TRLC_CPU_PAUSE(); }

    /**
     * @brief Reset (no-op for NoBackoff)
     * @complexity O(1)
     */
    void reset() noexcept
    {
        // No state to reset
    }
};

/**
 * @brief Yield to OS scheduler
 *
 * Best for:
 * - Moderate contention
 * - When other threads need CPU time
 * - Longer critical sections (100ns - 1μs)
 *
 * Worst for:
 * - Real-time systems (unpredictable delay)
 * - Very low contention (yield overhead wasted)
 *
 * @code
 * YieldBackoff backoff;
 * while (!cas_operation()) {
 *     backoff.backoff();  // std::this_thread::yield()
 * }
 * @endcode
 */
class YieldBackoff
{
  public:
    /**
     * @brief Yield to OS scheduler
     * @complexity O(1), ~50-500ns depending on scheduler
     */
    void backoff()
    {
        std::this_thread::yield();
        ++_attempts;
    }

    /**
     * @brief Reset attempt counter
     * @complexity O(1)
     */
    void reset() noexcept { _attempts = 0; }

    /**
     * @brief Get number of yield attempts
     * @return Number of times backoff() was called since last reset
     */
    TRLC_NODISCARD size_t attempts() const noexcept { return _attempts; }

  private:
    size_t _attempts{0};
};

/**
 * @brief Exponential backoff with configurable delays
 *
 * Starts with short delays, exponentially increases up to maximum.
 * Best general-purpose backoff strategy for most workloads.
 *
 * Best for:
 * - High contention
 * - Unknown/variable critical section length
 * - Power-sensitive applications
 *
 * Worst for:
 * - Real-time systems (unpredictable delays)
 * - Very low contention (unnecessary delays)
 *
 * @tparam MinNs Minimum delay in nanoseconds (default: 1μs)
 * @tparam MaxNs Maximum delay in nanoseconds (default: 1ms)
 *
 * @code
 * ExponentialBackoff<1000, 1000000> backoff;  // 1μs to 1ms
 * while (!cas_operation()) {
 *     backoff.backoff();  // 1μs, 2μs, 4μs, 8μs, ..., 1ms
 * }
 * backoff.reset();  // Success - reset for next operation
 * @endcode
 */
template<size_t MinNs = 1000, size_t MaxNs = 1000000>
class ExponentialBackoff
{
    static_assert(MinNs > 0, "MinNs must be positive");
    static_assert(MaxNs >= MinNs, "MaxNs must be >= MinNs");

  public:
    ExponentialBackoff() = default;

    /**
     * @brief Execute exponential backoff sleep
     *
     * Delay doubles on each call: MinNs, 2*MinNs, 4*MinNs, ..., MaxNs
     *
     * @complexity O(1) + sleep time
     * @memory_order Not applicable (no atomics)
     */
    void backoff()
    {
        // Calculate delay: min(current_delay, MaxNs)
        auto delay_ns = std::min<size_t>(_current_delay, MaxNs);

        // Sleep for calculated duration
        std::this_thread::sleep_for(std::chrono::nanoseconds(delay_ns));

        // Double for next time (exponential growth)
        _current_delay = std::min<size_t>(_current_delay * 2, MaxNs);
        ++_attempts;
    }

    /**
     * @brief Reset to minimum delay
     * @complexity O(1)
     */
    void reset() noexcept
    {
        _current_delay = MinNs;
        _attempts = 0;
    }

    /**
     * @brief Get current delay in nanoseconds
     * @return Current delay that will be used on next backoff()
     */
    TRLC_NODISCARD size_t currentDelay() const noexcept
    {
        return std::min<size_t>(_current_delay, MaxNs);
    }

    /**
     * @brief Get number of backoff attempts
     * @return Number of times backoff() was called since last reset
     */
    TRLC_NODISCARD size_t attempts() const noexcept { return _attempts; }

  private:
    size_t _current_delay{MinNs};
    size_t _attempts{0};
};

/**
 * @brief Hybrid: spin then yield/park
 *
 * Spins (CPU pause) for first N attempts, then yields to scheduler.
 * Combines low latency of spinning with fairness of yielding.
 *
 * Best for:
 * - Mixed workloads (short and long critical sections)
 * - When contention level is unknown
 * - General-purpose default choice
 *
 * @tparam SpinCount Number of spin attempts before yielding (default: 100)
 *
 * @code
 * SpinThenPark<100> backoff;  // Spin 100 times, then yield
 * while (!cas_operation()) {
 *     backoff.backoff();  // First 100: CPU pause, then: yield
 * }
 * @endcode
 */
template<size_t SpinCount = 100>
class SpinThenPark
{
    static_assert(SpinCount > 0, "SpinCount must be positive");

  public:
    SpinThenPark() = default;

    /**
     * @brief Execute hybrid backoff
     *
     * First SpinCount attempts: CPU pause (fast spin)
     * After SpinCount: yield to scheduler (fairness)
     *
     * @complexity O(1) for spin, ~50-500ns for yield
     */
    void backoff()
    {
        if (_attempts < SpinCount) {
            // Fast path: just pause CPU
            TRLC_CPU_PAUSE();
        } else {
            // Slow path: yield to scheduler
            std::this_thread::yield();
        }
        ++_attempts;
    }

    /**
     * @brief Reset attempt counter
     * @complexity O(1)
     */
    void reset() noexcept { _attempts = 0; }

    /**
     * @brief Get number of backoff attempts
     * @return Number of times backoff() was called since last reset
     */
    TRLC_NODISCARD size_t attempts() const noexcept { return _attempts; }

    /**
     * @brief Check if currently in spin phase
     * @return true if next backoff() will spin, false if will yield
     */
    TRLC_NODISCARD bool isSpinning() const noexcept { return _attempts < SpinCount; }

  private:
    size_t _attempts{0};
};

/**
 * @brief Recommended backoff strategies for common scenarios
 */
namespace backoff_recommendations
{
/// Real-time systems: Minimize latency, accept CPU cost
using RealTime = NoBackoff;

/// Low contention: Fast operations, occasional conflicts
using LowContention = SpinThenPark<50>;

/// Moderate contention: Balanced throughput and fairness
using ModerateContention = SpinThenPark<100>;

/// High contention: Maximize throughput, minimize CPU waste
using HighContention = ExponentialBackoff<1000, 100000>;

/// Power-sensitive: Minimize CPU usage
using PowerSaving = ExponentialBackoff<10000, 1000000>;

/// Default: Good balance for most use cases
using Default = SpinThenPark<100>;
}  // namespace backoff_recommendations

}  // namespace trlc::threadsafe::core
