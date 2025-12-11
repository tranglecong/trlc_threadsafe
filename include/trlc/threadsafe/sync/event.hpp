#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>

#include "trlc/threadsafe/config.hpp"

namespace trlc::threadsafe::sync
{

/**
 * @brief Event mode determines reset behavior after wake.
 */
enum class EventMode {
    Auto,   // Auto-reset: Event automatically resets after waking one thread
    Manual  //  Manual-reset: Event stays set until explicitly reset, wakes all threads
};

/**
 * @brief Manual or auto-reset event for thread synchronization.
 *
 * Event provides a reusable signaling mechanism similar to Windows events.
 * Unlike Notification (one-shot), Event can be set and reset multiple times.
 *
 * Mode behavior:
 * - Auto: set() wakes ONE waiting thread and automatically resets
 * - Manual: set() wakes ALL waiting threads, stays set until reset()
 *
 * Key properties:
 * - Reusable: Can be set/reset multiple times
 * - Fast path: Already-set check uses atomic without locking
 * - Timeout support: waitFor() with chrono duration
 *
 * Thread-safety: All methods are thread-safe and can be called concurrently.
 *
 * Example (Auto-reset):
 * @code
 *   Event<EventMode::Auto> work_ready;
 *
 *   // Producer
 *   work_ready.set();  // Wakes one consumer, auto-resets
 *
 *   // Consumer
 *   work_ready.wait();  // Only one wakes up
 * @endcode
 *
 * Example (Manual-reset):
 * @code
 *   Event<EventMode::Manual> shutdown;
 *
 *   // Coordinator
 *   shutdown.set();  // Wakes all workers
 *
 *   // Workers
 *   shutdown.wait();  // All wake up
 *   shutdown.reset();  // Explicit reset needed
 * @endcode
 */
template<EventMode Mode = EventMode::Auto>
class Event
{
  public:
    /**
     * @brief Constructs an Event in the non-set state by default.
     * @param initially_set If true, event starts in the set state
     */
    explicit Event(bool initially_set = false) noexcept : _set(initially_set) {}

    // Non-copyable, non-movable
    Event(const Event&) = delete;
    Event& operator=(const Event&) = delete;
    Event(Event&&) = delete;
    Event& operator=(Event&&) = delete;

    ~Event() { shutdown(); }

    /**
     * @brief Sets the event to signaled state.
     *
     * Behavior depends on mode:
     * - Auto: Wakes one waiting thread and automatically resets
     * - Manual: Wakes all waiting threads, stays set until reset()
     *
     * This is idempotent in Manual mode (multiple set() calls have same effect).
     * In Auto mode, each set() can wake one thread.
     *
     * Thread-safety: Safe to call concurrently from any thread.
     */
    void set()
    {
        std::lock_guard<std::mutex> lock(_mutex);
        _set.store(true, std::memory_order_release);

        if constexpr (Mode == EventMode::Auto) {
            _cv.notify_one();
        } else {
            _cv.notify_all();
        }
    }

    /**
     * @brief Resets the event to non-signaled state.
     *
     * After reset(), wait() will block until set() is called again.
     * In Auto mode, this is typically unnecessary as events auto-reset.
     *
     * Thread-safety: Safe to call concurrently from any thread.
     */
    void reset()
    {
        std::lock_guard<std::mutex> lock(_mutex);
        _set.store(false, std::memory_order_release);
    }

    /**
     * @brief Waits indefinitely for event to be set.
     *
     * Blocks the calling thread until set() is called.
     * If already set, returns immediately without blocking.
     *
     * Behavior depends on mode:
     * - Auto: Event automatically resets after this thread wakes
     * - Manual: Event remains set for other waiters
     *
     * Thread-safety: Safe to call concurrently from multiple threads.
     */
    void wait()
    {
        std::unique_lock<std::mutex> lock(_mutex);

        if constexpr (Mode == EventMode::Auto) {
            // Auto-reset: wait for set, then reset
            _cv.wait(lock, [this] { return _set.load(std::memory_order_acquire); });
            _set.store(false, std::memory_order_release);
        } else {
            // Manual-reset: just wait for set
            _cv.wait(lock, [this] { return _set.load(std::memory_order_acquire); });
        }
    }

    /**
     * @brief Waits for event with timeout.
     *
     * Blocks the calling thread until set() is called or the timeout expires.
     *
     * @param timeout Maximum duration to wait
     * @return true if event was set, false if timed out
     *
     * Thread-safety: Safe to call concurrently from multiple threads.
     */
    template<typename Rep, typename Period>
    bool waitFor(const std::chrono::duration<Rep, Period>& timeout)
    {
        std::unique_lock<std::mutex> lock(_mutex);

        bool result =
            _cv.wait_for(lock, timeout, [this] { return _set.load(std::memory_order_acquire); });

        if (result && Mode == EventMode::Auto) {
            _set.store(false, std::memory_order_release);
        }

        return result;
    }

    /**
     * @brief Checks if event is currently set.
     *
     * @return true if set() has been called and event is signaled, false otherwise
     *
     * Note: In Auto mode, this may return false immediately after set() if another
     * thread already consumed the event.
     *
     * Thread-safety: Safe to call concurrently from any thread.
     */
    TRLC_NODISCARD bool isSet() const noexcept { return _set.load(std::memory_order_acquire); }

    /**
     * @brief Shuts down the event, resetting it and waking all waiters.
     *
     * After shutdown(), the event is non-signaled and all waiting threads are notified.
     * This can be used to unblock threads during program termination or cleanup.
     *
     * Thread-safety: Safe to call concurrently from any thread.
     */
    void shutdown()
    {
        std::lock_guard<std::mutex> lock(_mutex);
        _set.store(false, std::memory_order_release);
        _cv.notify_all();
    }

  private:
    std::atomic<bool> _set;
    mutable std::mutex _mutex;
    std::condition_variable_any _cv;
};

}  // namespace trlc::threadsafe::sync
