#pragma once

#include <trlc/threadsafe/config.hpp>

#include <chrono>

namespace trlc::threadsafe::core
{

/**
 * @brief Absolute time point for timeout handling
 *
 * Deadline provides a type-safe way to represent absolute timeouts.
 * It uses steady_clock to be immune to system clock adjustments.
 *
 * Key features:
 * - Absolute time point (not relative duration)
 * - Special "never expires" state for infinite timeouts
 * - Efficient expiration checking
 * - Integrates with std::chrono
 *
 * @par Design Rationale
 *
 * Why absolute time instead of duration?
 * - Eliminates repeated "time remaining" calculations
 * - Prevents accumulating error in retry loops
 * - Single comparison for expiration check
 * - Matches condition_variable::wait_until semantics
 *
 * @par Thread Safety
 *
 * Deadline is not thread-safe. Each thread should have its own copy.
 * Methods are const-correct and noexcept where possible.
 *
 * @par Performance
 *
 * - sizeof(Deadline) = 16 bytes (time_point + bool flag)
 * - hasExpired(): single clock query + comparison
 * - timeRemaining(): clock query + subtraction
 * - Copy/move: POD-like semantics
 *
 * @par Example
 * @code
 * // Timeout in 100ms
 * Deadline deadline = Deadline::fromNow(100ms);
 *
 * while (!deadline.hasExpired()) {
 *     if (tryAcquireLock()) {
 *         break;
 *     }
 *     backoff();
 * }
 *
 * // No timeout (wait forever)
 * Deadline no_timeout = Deadline::never();
 * assert(no_timeout.isNever());
 * assert(!no_timeout.hasExpired());
 * @endcode
 *
 * @see StatusCode::deadline_exceeded
 */
class Deadline
{
  public:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;
    using Duration = Clock::duration;

    /**
     * @brief Create a deadline that never expires
     * @return Deadline representing infinite timeout
     *
     * Use this for operations that should block indefinitely.
     *
     * @par Complexity: O(1)
     * @par Thread-safety: Safe (no shared state)
     *
     * @par Example
     * @code
     * Deadline infinite = Deadline::never();
     * while (!infinite.hasExpired()) {
     *     // Infinite loop (deadline never expires)
     * }
     * @endcode
     */
    TRLC_NODISCARD static Deadline never() noexcept
    {
        Deadline d;
        d._never = true;
        return d;
    }

    /**
     * @brief Create a deadline at the current time (already expired)
     * @return Deadline representing immediate expiration
     *
     * Useful for non-blocking try operations.
     *
     * @par Complexity: O(1) + clock query (~10ns)
     * @par Thread-safety: Safe
     *
     * @par Example
     * @code
     * Deadline immediate = Deadline::now();
     * assert(immediate.hasExpired());  // Already expired
     * @endcode
     */
    TRLC_NODISCARD static Deadline now() noexcept { return Deadline(Clock::now()); }

    /**
     * @brief Create a deadline from a relative duration
     * @tparam Rep Duration representation type
     * @tparam Period Duration period type
     * @param duration Time from now until expiration
     * @return Deadline expiring after duration
     *
     * Most common way to create deadlines. Converts relative timeout
     * to absolute deadline.
     *
     * @par Complexity: O(1) + clock query (~10ns)
     * @par Thread-safety: Safe
     *
     * @par Example
     * @code
     * using namespace std::chrono_literals;
     *
     * Deadline d1 = Deadline::fromNow(100ms);
     * Deadline d2 = Deadline::fromNow(5s);
     * Deadline d3 = Deadline::fromNow(std::chrono::seconds(10));
     * @endcode
     */
    template<typename Rep, typename Period>
    TRLC_NODISCARD static Deadline
    fromNow(const std::chrono::duration<Rep, Period>& duration) noexcept
    {
        return Deadline(Clock::now() + duration);
    }

    /**
     * @brief Create a deadline from an absolute time point
     * @param tp Absolute time point
     * @return Deadline expiring at tp
     *
     * Use when you already have an absolute time point.
     *
     * @par Complexity: O(1)
     * @par Thread-safety: Safe
     *
     * @par Example
     * @code
     * auto tp = std::chrono::steady_clock::now() + 100ms;
     * Deadline d = Deadline::fromTimePoint(tp);
     * @endcode
     */
    TRLC_NODISCARD static Deadline fromTimePoint(TimePoint tp) noexcept { return Deadline(tp); }

    /**
     * @brief Check if deadline has expired
     * @return true if current time >= deadline, false otherwise
     *
     * Returns false for never-expiring deadlines.
     *
     * @par Complexity: O(1) + clock query (~10ns)
     * @par Thread-safety: Safe (const method)
     *
     * @par Example
     * @code
     * Deadline deadline = Deadline::fromNow(100ms);
     *
     * while (!deadline.hasExpired()) {
     *     doWork();
     * }
     * @endcode
     */
    TRLC_NODISCARD bool hasExpired() const noexcept
    {
        if (_never) {
            return false;
        }
        return Clock::now() >= _deadline;
    }

    /**
     * @brief Check if this is a never-expiring deadline
     * @return true if deadline will never expire
     *
     * @par Complexity: O(1)
     * @par Thread-safety: Safe (const method)
     *
     * @par Example
     * @code
     * Deadline d1 = Deadline::never();
     * assert(d1.isNever());
     *
     * Deadline d2 = Deadline::fromNow(100ms);
     * assert(!d2.isNever());
     * @endcode
     */
    TRLC_NODISCARD bool isNever() const noexcept { return _never; }

    /**
     * @brief Get time remaining until deadline
     * @return Duration until expiration, or max() if never expires
     *
     * Returns zero duration if already expired.
     * Returns Duration::max() if deadline is never.
     *
     * @par Complexity: O(1) + clock query (~10ns)
     * @par Thread-safety: Safe (const method)
     *
     * @par Example
     * @code
     * Deadline deadline = Deadline::fromNow(100ms);
     *
     * while (true) {
     *     auto remaining = deadline.timeRemaining();
     *     if (remaining <= 0ms) {
     *         break;  // Expired
     *     }
     *
     *     std::cout << "Time left: "
     *               << std::chrono::duration_cast<std::chrono::milliseconds>(remaining).count()
     *               << "ms\n";
     * }
     * @endcode
     */
    TRLC_NODISCARD Duration timeRemaining() const noexcept
    {
        if (_never) {
            return Duration::max();
        }

        auto now = Clock::now();
        if (now >= _deadline) {
            return Duration::zero();
        }

        return _deadline - now;
    }

    /**
     * @brief Get the absolute time point
     * @return TimePoint representing the deadline
     *
     * Returns TimePoint::max() for never-expiring deadlines.
     *
     * @par Complexity: O(1)
     * @par Thread-safety: Safe (const method)
     *
     * @par Example
     * @code
     * Deadline deadline = Deadline::fromNow(100ms);
     * auto tp = deadline.timePoint();
     *
     * // Use with condition_variable::wait_until
     * std::condition_variable cv;
     * std::unique_lock lock(mutex);
     * cv.wait_until(lock, tp, [&] { return ready; });
     * @endcode
     */
    TRLC_NODISCARD TimePoint timePoint() const noexcept
    {
        if (_never) {
            return TimePoint::max();
        }
        return _deadline;
    }

    /**
     * @brief Default constructor - creates already-expired deadline
     *
     * This is for convenience when you need a default-constructible
     * deadline object. The resulting deadline is already expired.
     *
     * @par Complexity: O(1) + clock query
     */
    Deadline() noexcept : _deadline(Clock::now()), _never(false) {}

  private:
    /**
     * @brief Private constructor from time point
     */
    explicit Deadline(TimePoint tp) noexcept : _deadline(tp), _never(false) {}

    TimePoint _deadline;  ///< Absolute expiration time
    bool _never;          ///< True if deadline never expires
};

}  // namespace trlc::threadsafe::core
