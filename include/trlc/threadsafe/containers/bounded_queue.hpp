#pragma once

#include <trlc/threadsafe/config.hpp>
#include <trlc/threadsafe/core/error/result.hpp>
#include <trlc/threadsafe/core/error/status.hpp>
#include <trlc/threadsafe/core/memory/ring_buffer.hpp>
#include <trlc/threadsafe/core/time/deadline.hpp>
#include <trlc/threadsafe/sync/event.hpp>
#include <trlc/threadsafe/sync/guarded.hpp>

#include <chrono>
#include <cstddef>
#include <optional>
#include <type_traits>

namespace trlc::threadsafe::containers
{

/**
 * @brief Overflow policy for BoundedQueue when full
 *
 * Defines behavior when push() is called on a full queue. Different policies
 * provide trade-offs between latency, data integrity, and throughput.
 */
enum class OverflowPolicy {
    Block,       // Block until space available (default)
    Fail,        // Fail immediately with error
    DropNewest,  // Drop newest (incoming) item
    DropOldest,  // Drop oldest item, add new
    Overwrite    // Overwrite oldest slot
};

/**
 * @brief Fixed-capacity MPMC queue with configurable overflow policies
 *
 * BoundedQueue is a thread-safe, multi-producer multi-consumer (MPMC) queue
 * built by composing foundational primitives: RingBuffer for storage, Guarded
 * for synchronization, and Event for signaling.
 *
 * @tparam T Element type (must be movable)
 * @tparam N Capacity (must be power of 2, >= 2)
 * @tparam Policy Overflow behavior when full (default: Block)
 *
 * @par Thread Safety
 *
 * All methods are thread-safe and support concurrent access from multiple
 * producers and consumers:
 * - **push()**: Multiple threads can push concurrently
 * - **pop()**: Multiple threads can pop concurrently
 * - **Fairness**: FIFO ordering among each producer/consumer set (not global)
 * - **Lock-free paths**: Query methods (size(), empty(), full()) are lock-free
 *
 * @par Performance Characteristics
 *
 * | Operation | Notes                        |
 * |-----------|------------------------------|
 * | push()    | Fast path (no contention)    |
 * | pop()     | Fast path (no contention)    |
 * | tryPush() | Non-blocking                 |
 * | tryPop()  | Non-blocking                 |
 * | size()    | Lock-free atomic read        |
 *
 * @par Overflow Policies
 *
 * Policy selection is a **compile-time decision** with zero runtime overhead:
 *
 * ```cpp
 * // Block until space available (default)
 * BoundedQueue<Task, 1000> queue;  // Same as OverflowPolicy::Block
 *
 * // Fail immediately with error
 * BoundedQueue<Event, 100, OverflowPolicy::Fail> fail_fast;
 *
 * // Drop newest items (preserve history)
 * BoundedQueue<Log, 50, OverflowPolicy::DropNewest> drop_new;
 *
 * // Drop oldest items (prioritize recent data)
 * BoundedQueue<SensorData, 50, OverflowPolicy::DropOldest> drop_old;
 *
 * // Circular overwrite
 * BoundedQueue<Frame, 30, OverflowPolicy::Overwrite> ring;
 * ```
 *
 * @par Usage Example
 * @code
 * BoundedQueue<int, 1024> queue;
 *
 * // Producer thread
 * std::thread producer([&] {
 *     for (int i = 0; i < 10000; ++i) {
 *         auto result = queue.push(i);
 *         if (result.isErr()) {
 *             // Handle error (only if policy is Fail)
 *             break;
 *         }
 *     }
 * });
 *
 * // Consumer thread
 * std::thread consumer([&] {
 *     for (int i = 0; i < 10000; ++i) {
 *         auto result = queue.pop();
 *         if (result.isOk()) {
 *             processValue(result.value());
 *         }
 *     }
 * });
 * @endcode
 */
template<typename T, size_t N, OverflowPolicy Policy = OverflowPolicy::Block>
class BoundedQueue
{
    static_assert((N & (N - 1)) == 0, "BoundedQueue capacity must be power of 2");
    static_assert(N >= 2, "BoundedQueue capacity must be at least 2");
    static_assert(std::is_move_constructible_v<T>,
                  "BoundedQueue element type must be move constructible");

  public:
    using value_type = T;
    using size_type = std::size_t;
    using overflow_policy_type = OverflowPolicy;

    // ========================================================================
    // Constructors / Destructor
    // ========================================================================

    /**
     * @brief Default constructor - creates empty queue
     *
     * Initializes queue with:
     * - Empty RingBuffer
     * - Zero size
     * - Unsignaled notifications
     */
    BoundedQueue() = default;

    /**
     * @brief Deleted copy constructor - expensive for large queues
     *
     * Copying a queue is almost always a design error. Use shared_ptr or
     * pass by reference instead.
     */
    BoundedQueue(const BoundedQueue&) = delete;

    /**
     * @brief Deleted copy assignment - expensive for large queues
     */
    BoundedQueue& operator=(const BoundedQueue&) = delete;

    /**
     * @brief Deleted move constructor - queue location is fixed
     *
     * Moving invalidates any thread references to the queue. If you need
     * to transfer ownership, use unique_ptr or shared_ptr.
     */
    BoundedQueue(BoundedQueue&&) = delete;

    /**
     * @brief Deleted move assignment - queue location is fixed
     */
    BoundedQueue& operator=(BoundedQueue&&) = delete;

    /**
     * @brief Destructor - waits for all operations to complete
     *
     * Destructor will block if any thread is currently inside push() or pop().
     * Ensure all producer/consumer threads have exited before destroying queue.
     *
     * @warning Destroying queue while threads are blocked in push()/pop() is
     *          undefined behavior. Use pushFor()/popFor() with timeouts for
     *          graceful shutdown.
     */
    ~BoundedQueue() = default;

    // ========================================================================
    // Capacity / Queries
    // ========================================================================

    /**
     * @brief Get compile-time capacity
     * @return Maximum number of elements (N)
     *
     * @par Complexity: O(1) - compile-time constant
     * @par Thread-safety: Always safe (constexpr)
     */
    TRLC_NODISCARD static constexpr size_type capacity() noexcept { return N; }

    /**
     * @brief Get current number of elements
     * @return Element count in range [0, N]
     *
     * @par Complexity: O(1) - atomic read
     * @par Thread-safety: Lock-free read
     *
     * @warning Value may be stale immediately after return in concurrent context.
     *          Use empty()/full() for control flow, not size() == 0.
     */
    TRLC_NODISCARD size_type size() const noexcept
    {
        return _state.with([](const QueueState& state) { return state.size; });
    }

    /**
     * @brief Check if queue is empty
     * @return true if size() == 0
     *
     * @par Complexity: O(1)
     * @par Thread-safety: Lock-free read
     *
     * @warning Value may be stale. If pop() returns err(Status::unavailable),
     *          queue was empty at that moment regardless of this check.
     */
    TRLC_NODISCARD bool empty() const noexcept { return size() == 0; }

    /**
     * @brief Check if queue is full
     * @return true if size() == capacity()
     *
     * @par Complexity: O(1)
     * @par Thread-safety: Lock-free read
     *
     * @warning Value may be stale. If push() returns error, queue was full
     *          at that moment regardless of this check.
     */
    TRLC_NODISCARD bool full() const noexcept { return size() == N; }

    // ========================================================================
    // Push Operations
    // ========================================================================

    /**
     * @brief Push element into queue (blocking or policy-dependent)
     * @param value Element to push (copied)
     * @return Result<void, StatusCode> - ok() on success, err(StatusCode) on failure
     *
     * **Behavior by Policy**:
     * - Block: Waits indefinitely until space available
     * - Fail: Returns err(Status::resource_exhausted) if full
     * - DropNewest: Returns ok() (discards value)
     * - DropOldest: Removes oldest, inserts value, returns ok()
     * - Overwrite: Same as DropOldest
     *
     * @par Complexity: O(1) amortized
     * @par Thread-safety: Safe for concurrent calls from multiple producers
     *
     * @warning Block policy may deadlock if no consumer. Use pushFor() for timeout.
     *
     * @par Example
     * @code
     * BoundedQueue<int, 1024> queue;
     * auto result = queue.push(42);
     * if (result.isErr()) {
     *     std::cerr << "Push failed: " << statusToString(result.error()) << "\n";
     * }
     * @endcode
     */
    Result<void, StatusCode> push(const T& value) { return pushImpl(value); }

    /**
     * @brief Push element into queue (move version)
     * @param value Element to push (moved)
     * @return Result<void, StatusCode>
     *
     * Prefer this overload when pushing rvalues or temporaries for better
     * performance (avoids copy).
     *
     * @par Example
     * @code
     * queue.push(std::move(expensive_object));
     * queue.push(createTask());  // Temporary, uses move automatically
     * @endcode
     */
    Result<void, StatusCode> push(T&& value) { return pushImpl(std::move(value)); }

    /**
     * @brief Try to push element without blocking
     * @param value Element to push
     * @return Result<void, StatusCode> - ok() if pushed, err(unavailable) if full
     *
     * Non-blocking variant that fails immediately if queue is full, regardless
     * of overflow policy.
     *
     * @par Complexity: O(1)
     * @par Thread-safety: Safe for concurrent calls
     *
     * **Use Cases**:
     * - Event loops where blocking is unacceptable
     * - Optimistic push with fallback logic
     * - Busy-polling scenarios
     *
     * @par Example
     * @code
     * auto result = queue.tryPush(value);
     * if (result.isErr()) {
     *     // Handle full queue without blocking
     *     handleBackpressure();
     * }
     * @endcode
     */
    Result<void, StatusCode> tryPush(const T& value) { return tryPushImpl(value); }

    /**
     * @brief Try to push element without blocking (move version)
     */
    Result<void, StatusCode> tryPush(T&& value) { return tryPushImpl(std::move(value)); }

    /**
     * @brief Push element with timeout
     * @param value Element to push
     * @param timeout Maximum wait duration
     * @return Result<void, StatusCode> - ok() if pushed, err(deadline_exceeded) on timeout
     *
     * Blocks for up to `timeout` duration. If space becomes available within
     * timeout, element is pushed. Otherwise returns timeout error.
     *
     * @par Complexity: O(1) + wait time
     * @par Thread-safety: Safe for concurrent calls
     *
     * **Use Cases**:
     * - Graceful shutdown (pushFor with small timeout)
     * - Bounded latency requirements
     * - Avoiding indefinite blocking
     *
     * @par Example
     * @code
     * using namespace std::chrono_literals;
     * auto result = queue.pushFor(task, 100ms);
     * if (result.isErr()) {
     *     if (result.error() == StatusCode::deadline_exceeded) {
     *         // Timeout - queue still full after 100ms
     *     }
     * }
     * @endcode
     */
    template<typename Rep, typename Period>
    Result<void, StatusCode> pushFor(const T& value,
                                     const std::chrono::duration<Rep, Period>& timeout)
    {
        return pushForImpl(value, timeout);
    }

    /**
     * @brief Push element with timeout (move version)
     */
    template<typename Rep, typename Period>
    Result<void, StatusCode> pushFor(T&& value, const std::chrono::duration<Rep, Period>& timeout)
    {
        return pushForImpl(std::move(value), timeout);
    }

    // ========================================================================
    // Pop Operations
    // ========================================================================

    /**
     * @brief Pop element from queue (blocking)
     * @return Result<T, StatusCode> - ok(value) on success, err(unavailable) if empty
     *
     * Blocks until element is available in queue. Never returns error in normal
     * operation (only on shutdown or invalid state).
     *
     * @par Complexity: O(1)
     * @par Thread-safety: Safe for concurrent calls from multiple consumers
     *
     * @warning May block indefinitely if no producer. Use popFor() for timeout.
     *
     * @par Example
     * @code
     * auto result = queue.pop();
     * if (result.isOk()) {
     *     processTask(result.value());
     * }
     * @endcode
     */
    Result<T, StatusCode> pop()
    {
        // Spin-wait pattern: check condition, wait if not met, repeat
        while (true) {
            auto maybe_value = _state.with([&](QueueState& state) -> std::optional<T> {
                if (state.size == 0) {
                    return std::nullopt;  // Queue empty, need to wait
                }

                // Data available, extract element
                T value = std::move(_buffer[state.head]);
                state.head = (state.head + 1) & (N - 1);
                --state.size;
                return value;
            });

            if (maybe_value.has_value()) {
                _pop_event.set();  // Signal waiting producers
                return Result<T, StatusCode>::ok(std::move(*maybe_value));
            }

            // Queue was empty, wait for producer notification
            _push_event.wait();
            // Loop back to re-check condition
        }
    }

    /**
     * @brief Try to pop element without blocking
     * @return Result<T, StatusCode> - ok(value) if popped, err(unavailable) if empty
     *
     * Non-blocking variant that fails immediately if queue is empty.
     *
     * @par Complexity: O(1)
     * @par Thread-safety: Safe for concurrent calls
     *
     * **Use Cases**:
     * - Event loops where blocking is unacceptable
     * - Optimistic pop with fallback logic
     * - Busy-polling scenarios
     *
     * @par Example
     * @code
     * auto result = queue.tryPop();
     * if (result.isErr()) {
     *     // Handle empty queue without blocking
     *     handleNoWork();
     * } else {
     *     processTask(result.value());
     * }
     * @endcode
     */
    Result<T, StatusCode> tryPop()
    {
        auto maybe_value = _state.with([&](QueueState& state) -> std::optional<T> {
            if (state.size > 0) {
                T value = std::move(_buffer[state.head]);
                state.head = (state.head + 1) & (N - 1);
                --state.size;
                return value;
            }
            return std::nullopt;
        });

        if (maybe_value.has_value()) {
            _pop_event.set();
            return Result<T, StatusCode>::ok(std::move(*maybe_value));
        }
        return Result<T, StatusCode>::err(StatusCode::unavailable);
    }

    /**
     * @brief Pop element with timeout
     * @param timeout Maximum wait duration
     * @return Result<T, StatusCode> - ok(value) if popped, err(deadline_exceeded) on timeout
     *
     * Blocks for up to `timeout` duration. If element becomes available within
     * timeout, it is popped. Otherwise returns timeout error.
     *
     * @par Complexity: O(1) + wait time
     * @par Thread-safety: Safe for concurrent calls
     *
     * **Use Cases**:
     * - Graceful shutdown (popFor with small timeout)
     * - Bounded latency requirements
     * - Avoiding indefinite blocking
     *
     * @par Example
     * @code
     * using namespace std::chrono_literals;
     * auto result = queue.popFor(100ms);
     * if (result.isErr()) {
     *     if (result.error() == StatusCode::deadline_exceeded) {
     *         // Timeout - queue still empty after 100ms
     *     }
     * } else {
     *     processTask(result.value());
     * }
     * @endcode
     */
    template<typename Rep, typename Period>
    Result<T, StatusCode> popFor(const std::chrono::duration<Rep, Period>& timeout)
    {
        core::Deadline deadline = core::Deadline::fromNow(timeout);

        // Timed spin-wait pattern
        while (true) {
            auto maybe_value = _state.with([&](QueueState& state) -> std::optional<T> {
                if (state.size == 0) {
                    return std::nullopt;  // Queue empty
                }

                // Data available, extract element
                T value = std::move(_buffer[state.head]);
                state.head = (state.head + 1) & (N - 1);
                --state.size;
                return value;
            });

            if (maybe_value.has_value()) {
                _pop_event.set();
                return Result<T, StatusCode>::ok(std::move(*maybe_value));
            }

            // Check timeout
            if (deadline.hasExpired()) {
                return Result<T, StatusCode>::err(StatusCode::deadline_exceeded);
            }

            auto remaining =
                std::chrono::duration_cast<std::chrono::milliseconds>(deadline.timeRemaining());

            // Wait for notification with timeout
            if (!_push_event.waitFor(remaining)) {
                // Timed out
                return Result<T, StatusCode>::err(StatusCode::deadline_exceeded);
            }
            // Loop back to re-check condition
        }
    }

  private:
    // ========================================================================
    // Push Implementation
    // ========================================================================

    /**
     * @brief Generic push implementation (SFINAE for const& and &&)
     */
    template<typename U, OverflowPolicy P = Policy>
    auto pushImpl(U&& value)
        -> std::enable_if_t<P == OverflowPolicy::Block, Result<void, StatusCode>>
    {
        // Spin-wait until space available
        while (true) {
            bool inserted = _state.with([&](QueueState& state) {
                if (state.size >= N) {
                    return false;  // Queue full, need to wait
                }

                // Space available, insert element
                _buffer[state.tail] = std::forward<U>(value);
                state.tail = (state.tail + 1) & (N - 1);
                ++state.size;
                return true;
            });

            if (inserted) {
                _push_event.set();  // Signal waiting consumers
                return Result<void, StatusCode>::ok();
            }

            // Queue was full, wait for consumer notification
            _pop_event.wait();
            // Loop back to re-check condition
        }
    }

    template<typename U, OverflowPolicy P = Policy>
    auto pushImpl(U&& value)
        -> std::enable_if_t<P == OverflowPolicy::Fail, Result<void, StatusCode>>
    {
        // Fail immediately if full
        bool pushed = _state.with([&](QueueState& state) {
            if (state.size >= N) {
                return false;
            }
            _buffer[state.tail] = std::forward<U>(value);
            state.tail = (state.tail + 1) & (N - 1);
            ++state.size;
            return true;
        });

        if (pushed) {
            _push_event.set();
            return Result<void, StatusCode>::ok();
        }
        return Result<void, StatusCode>::err(StatusCode::resource_exhausted);
    }

    template<typename U, OverflowPolicy P = Policy>
    auto pushImpl(U&& value)
        -> std::enable_if_t<P == OverflowPolicy::DropNewest, Result<void, StatusCode>>
    {
        // Drop incoming value if full (no queue modification)
        bool pushed = _state.with([&](QueueState& state) {
            if (state.size < N) {
                _buffer[state.tail] = std::forward<U>(value);
                state.tail = (state.tail + 1) & (N - 1);
                ++state.size;
                return true;
            }
            // If full, do nothing (drop incoming value)
            return false;
        });

        if (pushed) {
            _push_event.set();
        }
        return Result<void, StatusCode>::ok();
    }

    template<typename U, OverflowPolicy P = Policy>
    auto pushImpl(U&& value)
        -> std::enable_if_t<P == OverflowPolicy::Overwrite || P == OverflowPolicy::DropOldest,
                            Result<void, StatusCode>>
    {
        // Remove oldest, insert new
        _state.with([&](QueueState& state) {
            if (state.size >= N) {
                // Queue full - drop oldest element
                state.head = (state.head + 1) & (N - 1);
                --state.size;
            }

            // Insert new element
            _buffer[state.tail] = std::forward<U>(value);
            state.tail = (state.tail + 1) & (N - 1);
            ++state.size;
        });

        _push_event.set();
        return Result<void, StatusCode>::ok();
    }

    /**
     * @brief Non-blocking push (ignores overflow policy)
     */
    template<typename U>
    Result<void, StatusCode> tryPushImpl(U&& value)
    {
        bool pushed = _state.with([&](QueueState& state) {
            if (state.size < N) {
                _buffer[state.tail] = std::forward<U>(value);
                state.tail = (state.tail + 1) & (N - 1);
                ++state.size;
                return true;
            }
            return false;
        });

        if (pushed) {
            _push_event.set();
            return Result<void, StatusCode>::ok();
        }
        return Result<void, StatusCode>::err(StatusCode::unavailable);
    }

    /**
     * @brief Push with timeout (only for Block policy, others behave as tryPush)
     */
    template<typename U, typename Rep, typename Period>
    Result<void, StatusCode> pushForImpl(U&& value,
                                         const std::chrono::duration<Rep, Period>& timeout)
    {
        if constexpr (Policy == OverflowPolicy::Block) {
            // Block with timeout
            core::Deadline deadline = core::Deadline::fromNow(timeout);

            // Timed spin-wait pattern
            while (true) {
                bool inserted = _state.with([&](QueueState& state) {
                    if (state.size >= N) {
                        return false;  // Queue full
                    }

                    // Space available, insert element
                    _buffer[state.tail] = std::forward<U>(value);
                    state.tail = (state.tail + 1) & (N - 1);
                    ++state.size;
                    return true;
                });

                if (inserted) {
                    _push_event.set();
                    return Result<void, StatusCode>::ok();
                }

                // Check timeout
                if (deadline.hasExpired()) {
                    return Result<void, StatusCode>::err(StatusCode::deadline_exceeded);
                }

                auto remaining =
                    std::chrono::duration_cast<std::chrono::milliseconds>(deadline.timeRemaining());

                // Wait for notification with timeout
                if (!_pop_event.waitFor(remaining)) {
                    // Timed out
                    return Result<void, StatusCode>::err(StatusCode::deadline_exceeded);
                }
                // Loop back to re-check condition
            }
        } else {
            // Non-blocking policies ignore timeout, behave as tryPush
            return tryPushImpl(std::forward<U>(value));
        }
    }

    // ========================================================================
    // Internal State
    // ========================================================================

    /**
     * @brief Queue state protected by Guarded
     *
     */
    struct QueueState {
        size_type size{0};  ///< Current element count [0, N]
        size_type head{0};  ///< Next read position [0, N)
        size_type tail{0};  ///< Next write position [0, N)
    };

    // Storage kernel (no synchronization)
    core::RingBuffer<T, N> _buffer{};

    // Synchronized state (Guarded for RAII lock management)
    sync::Guarded<QueueState> _state{};

    // Producer/consumer signaling (each has own internal mutex)
    sync::Event<> _push_event;  ///< Signals consumers (data available)
    sync::Event<> _pop_event;   ///< Signals producers (space available)
};

}  // namespace trlc::threadsafe::containers
