#pragma once

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <utility>

#include "trlc/threadsafe/config.hpp"

namespace trlc::threadsafe::sync
{

/**
 * @brief One-time initialization primitive with better error handling than std::call_once.
 *
 * Once ensures a function is executed exactly once across multiple threads,
 * even in the presence of exceptions. Unlike std::call_once, Once provides:
 * - Query whether initialization has completed (isCalled())
 * - Exception-safe: other threads wait even if initialization throws
 * - Clear state machine: not-called → calling → called
 * - Waiting threads block until initialization completes
 *
 * Key properties:
 * - Thread-safe: Multiple threads can call() concurrently
 * - Exactly-once: Function executes exactly once, first caller wins
 * - Exception-safe: On exception, state allows retry by another thread
 * - Waiting: Other threads block until first call completes or throws
 *
 * Thread-safety: All methods are thread-safe and can be called concurrently.
 *
 * Example:
 * @code
 *   Once db_init;
 *   DatabaseConnection* db = nullptr;
 *
 *   DatabaseConnection* getConnection() {
 *       db_init.call([&] {
 *           db = new DatabaseConnection("localhost");
 *           db->connect();
 *       });
 *       return db;
 *   }
 *
 *   // Multiple threads call getConnection()
 *   // → Initialization happens exactly once
 * @endcode
 */
class Once
{
  public:
    /**
     * @brief Constructs Once in the not-called state.
     */
    Once() noexcept : _state(State::NotCalled) {}

    // Non-copyable, non-movable
    Once(const Once&) = delete;
    Once& operator=(const Once&) = delete;
    Once(Once&&) = delete;
    Once& operator=(Once&&) = delete;

    ~Once() = default;

    /**
     * @brief Calls the given function exactly once.
     *
     * The first thread to call this method will execute the function.
     * Other threads will block until the function completes (successfully or with exception).
     *
     * Exception handling:
     * - If func() throws, the exception propagates to the calling thread
     * - State reverts to NotCalled, allowing another thread to retry
     * - Waiting threads are woken up to check the state
     *
     * @param func Function to call exactly once (must be callable with no arguments)
     * @throws Any exception thrown by func
     *
     * Thread-safety: Safe to call concurrently from multiple threads.
     */
    template<typename F>
    void call(F&& func)
    {
        // Fast path: already called
        if (_state.load(std::memory_order_acquire) == State::Called) {
            return;
        }

        std::unique_lock<std::mutex> lock(_mutex);

        // Check again under lock
        while (true) {
            State current = _state.load(std::memory_order_acquire);

            if (current == State::Called) {
                // Already completed by another thread
                return;
            }
            if (current == State::NotCalled) {
                // We're the first, try to claim calling state
                State expected = State::NotCalled;
                if (_state.compare_exchange_strong(expected, State::Calling,
                                                   std::memory_order_acq_rel,
                                                   std::memory_order_acquire)) {
                    // We won the race, execute the function
                    lock.unlock();

                    try {
                        std::forward<F>(func)();

                        // Success: transition to Called state
                        lock.lock();
                        _state.store(State::Called, std::memory_order_release);
                        lock.unlock();
                        _cv.notify_all();
                        return;
                    } catch (...) {
                        // Exception: revert to NotCalled for retry
                        lock.lock();
                        _state.store(State::NotCalled, std::memory_order_release);
                        lock.unlock();
                        _cv.notify_all();
                        throw;  // Propagate exception to caller
                    }
                }
                // Lost the race, fall through to wait
            } else {
                // current == State::Calling
                // Another thread is executing, wait for completion
                _cv.wait(lock, [this] {
                    State s = _state.load(std::memory_order_acquire);
                    return s == State::Called || s == State::NotCalled;
                });
                // Loop back to check new state
            }
        }
    }

    /**
     * @brief Checks if the function has been called successfully.
     * @return true if call() has completed successfully, false otherwise
     * Note: Returns false if call() is in progress or threw an exception.
     * Thread-safety: Safe to call concurrently from any thread.
     */
    TRLC_NODISCARD bool isCalled() const noexcept
    {
        return _state.load(std::memory_order_acquire) == State::Called;
    }

  private:
    /**
     * @brief Internal state machine.
     */
    enum class State : int {
        NotCalled = 0,  ///< Initial state, no call attempted or exception occurred
        Calling = 1,    ///< First thread is executing the function
        Called = 2      ///< Function completed successfully
    };

    std::atomic<State> _state;
    mutable std::mutex _mutex;
    std::condition_variable _cv;
};

}  // namespace trlc::threadsafe::sync
