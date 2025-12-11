#pragma once

#include <trlc/threadsafe/containers/bounded_queue.hpp>
#include <trlc/threadsafe/containers/unbounded_queue.hpp>
#include <trlc/threadsafe/core/error/result.hpp>
#include <trlc/threadsafe/sync/notification.hpp>

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <type_traits>

namespace trlc::threadsafe::containers
{

// Bring Result into local scope
using trlc::threadsafe::Result;

// ============================================================================
// Buffer Policy Tags
// ============================================================================

/**
 * @brief Unbuffered channel policy - rendezvous synchronization
 *
 * Capacity 0: send() blocks until recv() is ready, and vice versa.
 * Both sender and receiver must be ready simultaneously for transfer.
 */
struct Unbuffered {
};

/**
 * @brief Bounded buffer channel policy
 * @tparam N Fixed capacity (must be power of 2)
 *
 * send() blocks when buffer is full, recv() blocks when empty.
 */
template<size_t N>
struct Bounded {
    static_assert((N & (N - 1)) == 0, "Bounded<N>: N must be power of 2");
    static_assert(N >= 2, "Bounded<N>: N must be at least 2");
    static constexpr size_t capacity = N;
};

/**
 * @brief Unbounded buffer channel policy
 *
 * send() never blocks (except OOM), recv() blocks when empty.
 * Memory grows dynamically with backlog.
 */
struct Unbounded {
};

// ============================================================================
// Channel Status Codes
// ============================================================================

/**
 * @brief Channel-specific status codes
 */
enum class ChannelStatus {
    ok = 0,         ///< Operation succeeded
    channelClosed,  ///< Channel is closed
    timeout,        ///< Operation timed out
    wouldBlock,     ///< Non-blocking operation would block
};

// ============================================================================
// Channel Implementation
// ============================================================================

/**
 * @brief Go-style CSP channel for message passing
 *
 * @tparam T Message type (must be move-constructible)
 * @tparam BufferPolicy Unbuffered, Bounded<N>, or Unbounded
 *
 * @par Architecture
 * Channel provides thread-safe, typed message passing between threads with
 * three buffering strategies:
 *
 * - **Unbuffered**: Rendezvous synchronization (capacity 0)
 *   - send() blocks until recv() ready
 *   - recv() blocks until send() ready
 *   - Synchronization point for sender/receiver
 *
 * - **Bounded<N>**: Fixed capacity buffer
 *   - send() blocks when buffer full
 *   - recv() blocks when buffer empty
 *   - Bounded memory footprint
 *
 * - **Unbounded**: Dynamic capacity buffer
 *   - send() never blocks (except OOM)
 *   - recv() blocks when buffer empty
 *   - Memory grows with backlog
 *
 * @par Performance (Typical)
 * - Unbuffered: send/recv (synchronization overhead)
 * - Bounded: send/recv
 * - Unbounded: send/recv (no blocking)
 *
 * @par Send Operations
 * @code
 * Channel<int> chan;
 *
 * // Blocking send
 * auto result = chan.send(42);
 * if (result.isErr()) { * closed * }
 *
 * // Non-blocking send
 * auto result = chan.trySend(42);
 * if (result.error() == ChannelStatus::wouldBlock) { * buffer full * }
 *
 * // Timed send
 * auto result = chan.sendFor(42, std::chrono::seconds(1));
 * if (result.error() == ChannelStatus::timeout) { * timed out * }
 * @endcode
 *
 * @par Receive Operations
 * @code
 * // Blocking receive
 * auto result = chan.recv();
 * if (result.isOk()) {
 *     int value = result.value();
 * }
 *
 * // Non-blocking receive
 * auto result = chan.tryRecv();
 * if (result.error() == ChannelStatus::wouldBlock) { * empty * }
 *
 * // Timed receive
 * auto result = chan.recvFor(std::chrono::seconds(1));
 * @endcode
 *
 * @par Close Semantics
 * @code
 * chan.close();  // Signal end-of-stream
 *
 * // After close():
 * // - send() returns ChannelStatus::channelClosed
 * // - recv() drains remaining messages, then returns ChannelStatus::channelClosed
 * @endcode
 *
 * @see select(), selectFor() for multi-channel multiplexing
 */
template<typename T, typename BufferPolicy = Unbuffered>
class Channel
{
    static_assert(std::is_move_constructible_v<T>, "Channel<T>: T must be move-constructible");

  public:
    using value_type = T;
    using buffer_policy = BufferPolicy;
    using size_type = std::size_t;

    // ========================================================================
    // Constructors / Destructor
    // ========================================================================

    /**
     * @brief Constructs a channel with specified buffer policy
     */
    Channel() : _closed(false)
    {
        if constexpr (std::is_same_v<BufferPolicy, Unbuffered>) {
            _unbuffered_state = std::make_unique<UnbufferedState>();
        } else if constexpr (is_bounded_v<BufferPolicy>) {
            _bounded_queue = std::make_unique<BoundedQueue<T, get_capacity<BufferPolicy>::value>>();
        } else {
            _unbounded_queue = std::make_unique<UnboundedQueue<T>>();
        }
    }

    /**
     * @brief Destructor - closes channel
     */
    ~Channel() { close(); }

    // Non-copyable, movable
    Channel(const Channel&) = delete;
    Channel& operator=(const Channel&) = delete;
    Channel(Channel&&) noexcept = default;
    Channel& operator=(Channel&&) noexcept = default;

    // ========================================================================
    // Send Operations
    // ========================================================================

    /**
     * @brief Send value (blocking)
     * @param value Value to send (copied)
     * @return ok() on success, err(closed) if channel closed
     *
     * @par Blocking Behavior
     * - Unbuffered: Blocks until receiver ready
     * - Bounded: Blocks when buffer full
     * - Unbounded: Never blocks (except OOM)
     */
    Result<void, ChannelStatus> send(const T& value)
    {
        if (_closed.load(std::memory_order_acquire)) {
            return Result<void, ChannelStatus>::err(ChannelStatus::channelClosed);
        }

        if constexpr (std::is_same_v<BufferPolicy, Unbuffered>) {
            return sendUnbuffered(value);
        } else if constexpr (is_bounded_v<BufferPolicy>) {
            return sendBounded(value);
        } else {
            return sendUnbounded(value);
        }
    }

    /**
     * @brief Send value by move (blocking)
     * @param value Value to send (moved)
     * @return ok() on success, err(closed) if channel closed
     */
    Result<void, ChannelStatus> send(T&& value)
    {
        if (_closed.load(std::memory_order_acquire)) {
            return Result<void, ChannelStatus>::err(ChannelStatus::channelClosed);
        }

        if constexpr (std::is_same_v<BufferPolicy, Unbuffered>) {
            return sendUnbuffered(std::move(value));
        } else if constexpr (is_bounded_v<BufferPolicy>) {
            return sendBounded(std::move(value));
        } else {
            return sendUnbounded(std::move(value));
        }
    }

    /**
     * @brief Try to send without blocking
     * @param value Value to send
     * @return ok() if sent, err(wouldBlock) if would block, err(closed) if closed
     */
    Result<void, ChannelStatus> trySend(const T& value)
    {
        if (_closed.load(std::memory_order_acquire)) {
            return Result<void, ChannelStatus>::err(ChannelStatus::channelClosed);
        }

        if constexpr (std::is_same_v<BufferPolicy, Unbuffered>) {
            return trySendUnbuffered(value);
        } else if constexpr (is_bounded_v<BufferPolicy>) {
            return trySendBounded(value);
        } else {
            return sendUnbounded(value);  // Unbounded never blocks
        }
    }

    /**
     * @brief Try to send by move without blocking
     * @param value Value to send (moved)
     * @return ok() if sent, err(wouldBlock) if would block, err(closed) if closed
     */
    Result<void, ChannelStatus> trySend(T&& value)
    {
        if (_closed.load(std::memory_order_acquire)) {
            return Result<void, ChannelStatus>::err(ChannelStatus::channelClosed);
        }

        if constexpr (std::is_same_v<BufferPolicy, Unbuffered>) {
            return trySendUnbuffered(std::move(value));
        } else if constexpr (is_bounded_v<BufferPolicy>) {
            return trySendBounded(std::move(value));
        } else {
            return sendUnbounded(std::move(value));  // Unbounded never blocks
        }
    }

    /**
     * @brief Send with timeout
     * @param value Value to send
     * @param timeout Maximum wait duration
     * @return ok() if sent, err(timeout) on timeout, err(closed) if closed
     */
    template<typename Rep, typename Period>
    Result<void, ChannelStatus> sendFor(const T& value,
                                        const std::chrono::duration<Rep, Period>& timeout)
    {
        if (_closed.load(std::memory_order_acquire)) {
            return Result<void, ChannelStatus>::err(ChannelStatus::channelClosed);
        }

        if constexpr (std::is_same_v<BufferPolicy, Unbuffered>) {
            return sendForUnbuffered(value, timeout);
        } else if constexpr (is_bounded_v<BufferPolicy>) {
            return sendForBounded(value, timeout);
        } else {
            return sendUnbounded(value);  // Unbounded never times out
        }
    }

    /**
     * @brief Send by move with timeout
     * @param value Value to send (moved)
     * @param timeout Maximum wait duration
     * @return ok() if sent, err(timeout) on timeout, err(closed) if closed
     */
    template<typename Rep, typename Period>
    Result<void, ChannelStatus> sendFor(T&& value,
                                        const std::chrono::duration<Rep, Period>& timeout)
    {
        if (_closed.load(std::memory_order_acquire)) {
            return Result<void, ChannelStatus>::err(ChannelStatus::channelClosed);
        }

        if constexpr (std::is_same_v<BufferPolicy, Unbuffered>) {
            return sendForUnbuffered(std::move(value), timeout);
        } else if constexpr (is_bounded_v<BufferPolicy>) {
            return sendForBounded(std::move(value), timeout);
        } else {
            return sendUnbounded(std::move(value));  // Unbounded never times out
        }
    }

    // ========================================================================
    // Receive Operations
    // ========================================================================

    /**
     * @brief Receive value (blocking)
     * @return ok(value) on success, err(closed) if channel closed and empty
     *
     * @par Blocking Behavior
     * - Blocks until value available or channel closed
     * - After close(), drains remaining buffered messages
     */
    Result<T, ChannelStatus> recv()
    {
        if constexpr (std::is_same_v<BufferPolicy, Unbuffered>) {
            return recvUnbuffered();
        } else if constexpr (is_bounded_v<BufferPolicy>) {
            return recvBounded();
        } else {
            return recvUnbounded();
        }
    }

    /**
     * @brief Try to receive without blocking
     * @return ok(value) if available, err(wouldBlock) if empty, err(closed) if closed
     */
    Result<T, ChannelStatus> tryRecv()
    {
        if constexpr (std::is_same_v<BufferPolicy, Unbuffered>) {
            return tryRecvUnbuffered();
        } else if constexpr (is_bounded_v<BufferPolicy>) {
            return tryRecvBounded();
        } else {
            return tryRecvUnbounded();
        }
    }

    /**
     * @brief Receive with timeout
     * @param timeout Maximum wait duration
     * @return ok(value) on success, err(timeout) on timeout, err(closed) if closed
     */
    template<typename Rep, typename Period>
    Result<T, ChannelStatus> recvFor(const std::chrono::duration<Rep, Period>& timeout)
    {
        if constexpr (std::is_same_v<BufferPolicy, Unbuffered>) {
            return recvForUnbuffered(timeout);
        } else if constexpr (is_bounded_v<BufferPolicy>) {
            return recvForBounded(timeout);
        } else {
            return recvForUnbounded(timeout);
        }
    }

    // ========================================================================
    // Control Operations
    // ========================================================================

    /**
     * @brief Close channel
     *
     * After close():
     * - send() returns err(closed)
     * - recv() drains remaining messages, then returns err(closed)
     * - All waiting threads are woken
     *
     * Idempotent: Multiple close() calls are safe.
     */
    void close() noexcept
    {
        bool expected = false;
        if (_closed.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
            // Wake all waiters
            if constexpr (std::is_same_v<BufferPolicy, Unbuffered>) {
                _unbuffered_state->sender_ready.notifyAll();
                _unbuffered_state->receiver_ready.notifyAll();
            }
        }
    }

    /**
     * @brief Check if channel is closed
     * @return true if close() has been called
     */
    TRLC_NODISCARD bool isClosed() const noexcept
    {
        return _closed.load(std::memory_order_acquire);
    }

    /**
     * @brief Get approximate number of buffered messages
     * @return Message count (0 for Unbuffered)
     *
     * @warning Value may be stale in concurrent context
     */
    TRLC_NODISCARD size_type size() const noexcept
    {
        if constexpr (std::is_same_v<BufferPolicy, Unbuffered>) {
            return 0;
        } else if constexpr (is_bounded_v<BufferPolicy>) {
            return _bounded_queue ? _bounded_queue->size() : 0;
        } else {
            return _unbounded_queue ? _unbounded_queue->size() : 0;
        }
    }

    /**
     * @brief Check if channel buffer is empty
     * @return true if no messages buffered (always true for Unbuffered)
     */
    TRLC_NODISCARD bool empty() const noexcept { return size() == 0; }

  private:
    // ========================================================================
    // Unbuffered Implementation (Rendezvous)
    // ========================================================================

    struct UnbufferedState {
        std::mutex mutex;
        std::optional<T> handoff_value;
        sync::Notification sender_ready;
        sync::Notification receiver_ready;
        bool receiver_waiting = false;
        bool sender_waiting = false;
    };

    template<typename U>
    Result<void, ChannelStatus> sendUnbuffered(U&& value)
    {
        std::unique_lock<std::mutex> lock(_unbuffered_state->mutex);

        // Wait for receiver
        while (!_unbuffered_state->receiver_waiting) {
            if (_closed.load(std::memory_order_acquire)) {
                return Result<void, ChannelStatus>::err(ChannelStatus::channelClosed);
            }
            _unbuffered_state->sender_waiting = true;
            lock.unlock();
            _unbuffered_state->receiver_ready.wait();
            lock.lock();
            _unbuffered_state->sender_waiting = false;
        }

        // Handoff value to receiver
        _unbuffered_state->handoff_value = std::forward<U>(value);
        _unbuffered_state->receiver_waiting = false;
        _unbuffered_state->sender_ready.notify();

        return Result<void, ChannelStatus>::ok();
    }

    template<typename U>
    Result<void, ChannelStatus> trySendUnbuffered(U&& value)
    {
        std::unique_lock<std::mutex> lock(_unbuffered_state->mutex, std::try_to_lock);
        if (!lock.owns_lock()) {
            return Result<void, ChannelStatus>::err(ChannelStatus::wouldBlock);
        }

        if (!_unbuffered_state->receiver_waiting) {
            return Result<void, ChannelStatus>::err(ChannelStatus::wouldBlock);
        }

        _unbuffered_state->handoff_value = std::forward<U>(value);
        _unbuffered_state->receiver_waiting = false;
        _unbuffered_state->sender_ready.notify();

        return Result<void, ChannelStatus>::ok();
    }

    template<typename U, typename Rep, typename Period>
    Result<void, ChannelStatus> sendForUnbuffered(U&& value,
                                                  const std::chrono::duration<Rep, Period>& timeout)
    {
        auto deadline = std::chrono::steady_clock::now() + timeout;
        std::unique_lock<std::mutex> lock(_unbuffered_state->mutex);

        while (!_unbuffered_state->receiver_waiting) {
            if (_closed.load(std::memory_order_acquire)) {
                return Result<void, ChannelStatus>::err(ChannelStatus::channelClosed);
            }

            auto now = std::chrono::steady_clock::now();
            if (now >= deadline) {
                return Result<void, ChannelStatus>::err(ChannelStatus::timeout);
            }

            _unbuffered_state->sender_waiting = true;
            lock.unlock();
            bool notified = _unbuffered_state->receiver_ready.waitFor(deadline - now);
            lock.lock();
            _unbuffered_state->sender_waiting = false;

            if (!notified) {
                return Result<void, ChannelStatus>::err(ChannelStatus::timeout);
            }
        }

        _unbuffered_state->handoff_value = std::forward<U>(value);
        _unbuffered_state->receiver_waiting = false;
        _unbuffered_state->sender_ready.notify();

        return Result<void, ChannelStatus>::ok();
    }

    Result<T, ChannelStatus> recvUnbuffered()
    {
        std::unique_lock<std::mutex> lock(_unbuffered_state->mutex);

        // Signal receiver ready and wait for sender
        _unbuffered_state->receiver_waiting = true;
        _unbuffered_state->receiver_ready.notify();

        while (!_unbuffered_state->handoff_value.has_value()) {
            if (_closed.load(std::memory_order_acquire)) {
                _unbuffered_state->receiver_waiting = false;
                return Result<T, ChannelStatus>::err(ChannelStatus::channelClosed);
            }

            lock.unlock();
            _unbuffered_state->sender_ready.wait();
            lock.lock();
        }

        T value = std::move(*_unbuffered_state->handoff_value);
        _unbuffered_state->handoff_value.reset();
        _unbuffered_state->receiver_waiting = false;

        return Result<T, ChannelStatus>::ok(std::move(value));
    }

    Result<T, ChannelStatus> tryRecvUnbuffered()
    {
        std::unique_lock<std::mutex> lock(_unbuffered_state->mutex, std::try_to_lock);
        if (!lock.owns_lock()) {
            return Result<T, ChannelStatus>::err(ChannelStatus::wouldBlock);
        }

        if (!_unbuffered_state->handoff_value.has_value()) {
            return Result<T, ChannelStatus>::err(ChannelStatus::wouldBlock);
        }

        T value = std::move(*_unbuffered_state->handoff_value);
        _unbuffered_state->handoff_value.reset();

        return Result<T, ChannelStatus>::ok(std::move(value));
    }

    template<typename Rep, typename Period>
    Result<T, ChannelStatus> recvForUnbuffered(const std::chrono::duration<Rep, Period>& timeout)
    {
        auto deadline = std::chrono::steady_clock::now() + timeout;
        std::unique_lock<std::mutex> lock(_unbuffered_state->mutex);

        _unbuffered_state->receiver_waiting = true;
        _unbuffered_state->receiver_ready.notify();

        while (!_unbuffered_state->handoff_value.has_value()) {
            if (_closed.load(std::memory_order_acquire)) {
                _unbuffered_state->receiver_waiting = false;
                return Result<T, ChannelStatus>::err(ChannelStatus::channelClosed);
            }

            auto now = std::chrono::steady_clock::now();
            if (now >= deadline) {
                _unbuffered_state->receiver_waiting = false;
                return Result<T, ChannelStatus>::err(ChannelStatus::timeout);
            }

            lock.unlock();
            bool notified = _unbuffered_state->sender_ready.waitFor(deadline - now);
            lock.lock();

            if (!notified && !_unbuffered_state->handoff_value.has_value()) {
                _unbuffered_state->receiver_waiting = false;
                return Result<T, ChannelStatus>::err(ChannelStatus::timeout);
            }
        }

        T value = std::move(*_unbuffered_state->handoff_value);
        _unbuffered_state->handoff_value.reset();
        _unbuffered_state->receiver_waiting = false;

        return Result<T, ChannelStatus>::ok(std::move(value));
    }

    // ========================================================================
    // Bounded Implementation
    // ========================================================================

    template<typename U>
    Result<void, ChannelStatus> sendBounded(U&& value)
    {
        auto result = _bounded_queue->push(std::forward<U>(value));
        if (result.isErr()) {
            if (_closed.load(std::memory_order_acquire)) {
                return Result<void, ChannelStatus>::err(ChannelStatus::channelClosed);
            }
            // Should not happen with OverflowPolicy::Block
            return Result<void, ChannelStatus>::err(ChannelStatus::wouldBlock);
        }
        return Result<void, ChannelStatus>::ok();
    }

    template<typename U>
    Result<void, ChannelStatus> trySendBounded(U&& value)
    {
        auto result = _bounded_queue->tryPush(std::forward<U>(value));
        if (result.isErr()) {
            if (_closed.load(std::memory_order_acquire)) {
                return Result<void, ChannelStatus>::err(ChannelStatus::channelClosed);
            }
            return Result<void, ChannelStatus>::err(ChannelStatus::wouldBlock);
        }
        return Result<void, ChannelStatus>::ok();
    }

    template<typename U, typename Rep, typename Period>
    Result<void, ChannelStatus> sendForBounded(U&& value,
                                               const std::chrono::duration<Rep, Period>& timeout)
    {
        auto result = _bounded_queue->pushFor(std::forward<U>(value), timeout);
        if (result.isErr()) {
            if (_closed.load(std::memory_order_acquire)) {
                return Result<void, ChannelStatus>::err(ChannelStatus::channelClosed);
            }
            return Result<void, ChannelStatus>::err(ChannelStatus::timeout);
        }
        return Result<void, ChannelStatus>::ok();
    }

    Result<T, ChannelStatus> recvBounded()
    {
        // Loop with timeout to periodically check closed flag
        while (true) {
            // Try non-blocking first
            auto result = _bounded_queue->tryPop();
            if (result.isOk()) {
                return Result<T, ChannelStatus>::ok(result.value());
            }

            // Check if closed
            if (_closed.load(std::memory_order_acquire)) {
                // Closed - try one more time to drain any buffered data
                result = _bounded_queue->tryPop();
                if (result.isErr()) {
                    return Result<T, ChannelStatus>::err(ChannelStatus::channelClosed);
                }
                return Result<T, ChannelStatus>::ok(result.value());
            }

            // Wait with timeout to allow checking closed flag
            result = _bounded_queue->popFor(std::chrono::milliseconds(10));
            if (result.isOk()) {
                return Result<T, ChannelStatus>::ok(result.value());
            }
            // Timeout - loop to check closed flag again
        }
    }

    Result<T, ChannelStatus> tryRecvBounded()
    {
        auto result = _bounded_queue->tryPop();
        if (result.isErr()) {
            if (_closed.load(std::memory_order_acquire) && _bounded_queue->empty()) {
                return Result<T, ChannelStatus>::err(ChannelStatus::channelClosed);
            }
            return Result<T, ChannelStatus>::err(ChannelStatus::wouldBlock);
        }
        return Result<T, ChannelStatus>::ok(result.value());
    }

    template<typename Rep, typename Period>
    Result<T, ChannelStatus> recvForBounded(const std::chrono::duration<Rep, Period>& timeout)
    {
        auto deadline = std::chrono::steady_clock::now() + timeout;

        while (true) {
            // Try non-blocking first
            auto result = _bounded_queue->tryPop();
            if (result.isOk()) {
                return Result<T, ChannelStatus>::ok(result.value());
            }

            // Check if closed
            if (_closed.load(std::memory_order_acquire)) {
                return Result<T, ChannelStatus>::err(ChannelStatus::channelClosed);
            }

            // Check timeout
            auto now = std::chrono::steady_clock::now();
            if (now >= deadline) {
                return Result<T, ChannelStatus>::err(ChannelStatus::timeout);
            }

            // Wait for a short duration to allow close detection
            auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now);
            auto wait_time = std::min(remaining, std::chrono::milliseconds(10));
            result = _bounded_queue->popFor(wait_time);
            if (result.isOk()) {
                return Result<T, ChannelStatus>::ok(result.value());
            }
        }
    }

    // ========================================================================
    // Unbounded Implementation
    // ========================================================================

    template<typename U>
    Result<void, ChannelStatus> sendUnbounded(U&& value)
    {
        auto result = _unbounded_queue->push(std::forward<U>(value));
        if (result.isErr()) {
            // OOM or closed
            return Result<void, ChannelStatus>::err(ChannelStatus::channelClosed);
        }
        return Result<void, ChannelStatus>::ok();
    }

    Result<T, ChannelStatus> recvUnbounded()
    {
        // Loop with timeout to periodically check closed flag
        while (true) {
            // Try non-blocking first
            auto result = _unbounded_queue->tryPop();
            if (result.isOk()) {
                return Result<T, ChannelStatus>::ok(result.value());
            }

            // Check if closed
            if (_closed.load(std::memory_order_acquire)) {
                // Closed - try one more time to drain any buffered data
                result = _unbounded_queue->tryPop();
                if (result.isErr()) {
                    return Result<T, ChannelStatus>::err(ChannelStatus::channelClosed);
                }
                return Result<T, ChannelStatus>::ok(result.value());
            }

            // Wait with timeout to allow checking closed flag
            result = _unbounded_queue->popFor(std::chrono::milliseconds(10));
            if (result.isOk()) {
                return Result<T, ChannelStatus>::ok(result.value());
            }
            // Timeout - loop to check closed flag again
        }
    }

    Result<T, ChannelStatus> tryRecvUnbounded()
    {
        auto result = _unbounded_queue->tryPop();
        if (result.isErr()) {
            if (_closed.load(std::memory_order_acquire) && _unbounded_queue->empty()) {
                return Result<T, ChannelStatus>::err(ChannelStatus::channelClosed);
            }
            return Result<T, ChannelStatus>::err(ChannelStatus::wouldBlock);
        }
        return Result<T, ChannelStatus>::ok(result.value());
    }

    template<typename Rep, typename Period>
    Result<T, ChannelStatus> recvForUnbounded(const std::chrono::duration<Rep, Period>& timeout)
    {
        auto deadline = std::chrono::steady_clock::now() + timeout;

        while (true) {
            auto result = _unbounded_queue->tryPop();
            if (result.isOk()) {
                return Result<T, ChannelStatus>::ok(result.value());
            }

            if (_closed.load(std::memory_order_acquire) && _unbounded_queue->empty()) {
                return Result<T, ChannelStatus>::err(ChannelStatus::channelClosed);
            }

            auto now = std::chrono::steady_clock::now();
            if (now >= deadline) {
                return Result<T, ChannelStatus>::err(ChannelStatus::timeout);
            }

            // Spin briefly before checking again
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
    }

    // ========================================================================
    // Type Traits
    // ========================================================================

    template<typename>
    struct is_bounded : std::false_type {
    };

    template<size_t N>
    struct is_bounded<Bounded<N>> : std::true_type {
    };

    template<typename Policy>
    static constexpr bool is_bounded_v = is_bounded<Policy>::value;

    // Get capacity for bounded policy
    template<typename Policy>
    struct get_capacity {
        static constexpr size_t value = 16;
    };  // Default for non-bounded

    template<size_t N>
    struct get_capacity<Bounded<N>> {
        static constexpr size_t value = N;
    };

    // ========================================================================
    // Member Variables
    // ========================================================================

    std::atomic<bool> _closed;

    // Policy-specific storage (only one is active)
    std::unique_ptr<UnbufferedState> _unbuffered_state;
    std::unique_ptr<BoundedQueue<T, get_capacity<BufferPolicy>::value>> _bounded_queue;
    std::unique_ptr<UnboundedQueue<T>> _unbounded_queue;
};

// ============================================================================
// select() Multiplexing
// ============================================================================

/**
 * @brief Wait on multiple channels, return index of first ready
 *
 * Attempts to receive from any of the provided channels. Returns the index
 * of the first channel that has data available.
 *
 * @tparam Channels Channel types (must all be Channel<T, Policy>)
 * @param channels Channel references to select on
 * @return ok(index) with index of ready channel, err(closed) if all closed
 *
 * @par Algorithm
 * 1. Poll all channels with tryRecv()
 * 2. If any has data, return that index
 * 3. If all closed, return err(closed)
 * 4. Otherwise sleep briefly and retry
 *
 * @par Example
 * @code
 * Channel<int> chan1, chan2, chan3;
 *
 * auto result = select(chan1, chan2, chan3);
 * if (result.isOk()) {
 *     size_t ready_index = result.value();
 *     // Channel at ready_index has data
 * }
 * @endcode
 */
template<typename... Channels>
Result<size_t, ChannelStatus> select(Channels&... channels)
{
    constexpr size_t num_channels = sizeof...(Channels);
    std::array<bool, num_channels> closed_flags = {};
    size_t ready_index = num_channels;  // Invalid index initially

    while (true) {
        // Poll all channels
        size_t index = 0;
        bool all_closed = true;
        ready_index = num_channels;

        (([&]() {
             if (!closed_flags[index] && ready_index == num_channels) {
                 auto result = channels.tryRecv();
                 if (result.isOk()) {
                     // Found ready channel - value consumed, caller doesn't need to recv again
                     ready_index = index;
                 } else if (result.error() != ChannelStatus::channelClosed) {
                     all_closed = false;
                 } else {
                     closed_flags[index] = true;
                 }
             }
             ++index;
         }()),
         ...);

        // If we found a ready channel, return its index
        if (ready_index < num_channels) {
            return Result<size_t, ChannelStatus>::ok(ready_index);
        }

        if (all_closed) {
            return Result<size_t, ChannelStatus>::err(ChannelStatus::channelClosed);
        }

        // Sleep briefly before retry
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
}

/**
 * @brief Wait on multiple channels with timeout
 *
 * @tparam Channels Channel types
 * @param timeout Maximum wait duration
 * @param channels Channel references to select on
 * @return ok(index) with index of ready channel, err(timeout) or err(closed)
 *
 * @par Example
 * @code
 * auto result = selectFor(std::chrono::seconds(5), chan1, chan2, chan3);
 * if (result.isOk()) {
 *     size_t ready_index = result.value();
 * } else if (result.error() == ChannelStatus::timeout) {
 *     // No channel ready within 5 seconds
 * }
 * @endcode
 */
template<typename Rep, typename Period, typename... Channels>
Result<size_t, ChannelStatus> selectFor(const std::chrono::duration<Rep, Period>& timeout,
                                        Channels&... channels)
{
    auto deadline = std::chrono::steady_clock::now() + timeout;
    constexpr size_t num_channels = sizeof...(Channels);
    std::array<bool, num_channels> closed_flags = {};
    size_t ready_index = num_channels;

    while (true) {
        // Check timeout
        auto now = std::chrono::steady_clock::now();
        if (now >= deadline) {
            return Result<size_t, ChannelStatus>::err(ChannelStatus::timeout);
        }

        // Poll all channels
        size_t index = 0;
        bool all_closed = true;
        ready_index = num_channels;

        (([&]() {
             if (!closed_flags[index] && ready_index == num_channels) {
                 auto result = channels.tryRecv();
                 if (result.isOk()) {
                     // Found ready channel - value consumed, caller doesn't need to recv again
                     ready_index = index;
                 } else if (result.error() != ChannelStatus::channelClosed) {
                     all_closed = false;
                 } else {
                     closed_flags[index] = true;
                 }
             }
             ++index;
         }()),
         ...);

        // If we found a ready channel, return its index
        if (ready_index < num_channels) {
            return Result<size_t, ChannelStatus>::ok(ready_index);
        }

        if (all_closed) {
            return Result<size_t, ChannelStatus>::err(ChannelStatus::channelClosed);
        }

        // Sleep briefly before retry
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
}

}  // namespace trlc::threadsafe::containers
