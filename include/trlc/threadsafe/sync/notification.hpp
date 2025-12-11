#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>

#include "trlc/threadsafe/config.hpp"

namespace trlc::threadsafe::sync
{

/**
 * @brief One-shot thread notification primitive.
 *
 * Notification provides a simple mechanism for one-time signaling between threads.
 * Once notified, all current and future waiters will immediately proceed.
 *
 * Key properties:
 * - One-shot: Once notified, stays notified forever
 * - Fast path: Already-notified check uses atomic without locking
 * - Multiple waiters: notifyAll() wakes all waiting threads
 * - Timeout support: waitFor() with chrono duration
 *
 * Thread-safety: All methods are thread-safe and can be called concurrently.
 *
 * Example:
 * @code
 *   Notification ready;
 *
 *   std::thread worker([&] {
 *       // Do work...
 *       ready.notify();
 *   });
 *
 *   ready.wait();  // Blocks until notified
 *   worker.join();
 * @endcode
 */
class Notification
{
  public:
    /**
     * @brief Constructs a Notification in the non-notified state.
     */
    Notification() noexcept : _notified(false) {}

    // Non-copyable, non-movable
    Notification(const Notification&) = delete;
    Notification& operator=(const Notification&) = delete;
    Notification(Notification&&) = delete;
    Notification& operator=(Notification&&) = delete;

    ~Notification() = default;

    /**
     * @brief Notifies one waiting thread.
     *
     * Sets the notification state and wakes one waiting thread.
     * If no threads are waiting, the next call to wait() will return immediately.
     * This is idempotent - calling notify() multiple times has the same effect as calling it once.
     *
     * Thread-safety: Safe to call concurrently from any thread.
     */
    void notify()
    {
        {
            std::lock_guard<std::mutex> lock(_mutex);
            _notified.store(true, std::memory_order_release);
        }
        _cv.notify_one();
    }

    /**
     * @brief Notifies all waiting threads.
     *
     * Sets the notification state and wakes all waiting threads.
     * If no threads are waiting, all future calls to wait() will return immediately.
     * This is idempotent - calling notifyAll() multiple times has the same effect as calling it
     * once.
     *
     * Thread-safety: Safe to call concurrently from any thread.
     */
    void notifyAll()
    {
        {
            std::lock_guard<std::mutex> lock(_mutex);
            _notified.store(true, std::memory_order_release);
        }
        _cv.notify_all();
    }

    /**
     * @brief Waits indefinitely for notification.
     *
     * Blocks the calling thread until notify() or notifyAll() is called.
     * If already notified, returns immediately without blocking.
     *
     * Thread-safety: Safe to call concurrently from multiple threads.
     */
    void wait()
    {
        // Fast path: check if already notified without locking
        if (_notified.load(std::memory_order_acquire)) {
            return;
        }

        // Slow path: wait on condition variable
        std::unique_lock<std::mutex> lock(_mutex);
        _cv.wait(lock, [this] { return _notified.load(std::memory_order_acquire); });
    }

    /**
     * @brief Waits for notification with timeout.
     *
     * Blocks the calling thread until notify()/notifyAll() is called or the timeout expires.
     *
     * @param timeout Maximum duration to wait
     * @return true if notified, false if timed out
     *
     * Thread-safety: Safe to call concurrently from multiple threads.
     */
    template<typename Rep, typename Period>
    bool waitFor(const std::chrono::duration<Rep, Period>& timeout)
    {
        // Fast path: check if already notified
        if (_notified.load(std::memory_order_acquire)) {
            return true;
        }

        // Slow path: wait with timeout
        std::unique_lock<std::mutex> lock(_mutex);
        return _cv.wait_for(lock, timeout,
                            [this] { return _notified.load(std::memory_order_acquire); });
    }

    /**
     * @brief Checks if notification has been triggered.
     *
     * @return true if notify() or notifyAll() has been called, false otherwise
     *
     * Thread-safety: Safe to call concurrently from any thread.
     */
    TRLC_NODISCARD bool isNotified() const noexcept
    {
        return _notified.load(std::memory_order_acquire);
    }

  private:
    std::atomic<bool> _notified;
    mutable std::mutex _mutex;
    std::condition_variable_any _cv;
};

}  // namespace trlc::threadsafe::sync
