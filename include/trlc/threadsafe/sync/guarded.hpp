#pragma once

#include <chrono>
#include <mutex>
#include <utility>

#include "trlc/threadsafe/core/error/option.hpp"

namespace trlc::threadsafe::sync
{

/**
 * @brief Guarded<T> - RAII-based synchronized access to data
 *
 * Guarded wraps a value T and a mutex, providing safe concurrent access
 * through lambda-scoped locking or manual RAII guards. Direct access to
 * the wrapped value is impossible - all access must go through locking.
 *
 * Philosophy: Force correct usage through API design, not documentation.
 *
 * Design:
 * - Template parameters: T (data type), Mutex (std::mutex by default)
 * - Member variables: _mutex (mutable for const methods), _value
 * - Lambda-scoped access via with() - automatic RAII
 * - Manual locking via lock() returns RAII Guard
 * - tryLock() returns Option<Guard> (None if already locked)
 * - tryLockFor() with std::chrono::duration timeout
 *
 * Guards:
 * - Guard: holds std::unique_lock, provides operator-> for access
 * - ConstGuard: const variant for const methods
 * - Guards are movable but not copyable (prevent double-unlock)
 *
 * Example:
 * @code
 * struct BankAccount {
 *     double balance = 0.0;
 *     void deposit(double amount) { balance += amount; }
 * };
 *
 * Guarded<BankAccount> account;
 *
 * // Lambda-scoped locking
 * account.with([](auto& acc) {
 *     acc.deposit(100.0);
 * });
 *
 * // Return value from lambda
 * double balance = account.with([](const auto& acc) {
 *     return acc.balance;
 * });
 *
 * // Manual locking
 * {
 *     auto guard = account.lock();
 *     guard->deposit(50);
 * }  // Automatically unlocked
 *
 * // Try lock with fallback
 * auto maybe_guard = account.tryLock();
 * if (maybe_guard.isSome()) {
 *     maybe_guard.value()->deposit(25);
 * } else {
 *     // Already locked - do something else
 * }
 * @endcode
 *
 * @tparam T The type of data to protect
 * @tparam Mutex The mutex type (std::mutex, std::timed_mutex, etc.)
 */
template<typename T, typename Mutex = std::mutex>
class Guarded
{
  public:
    // Forward declarations
    class Guard;
    class ConstGuard;

    /**
     * @brief Default constructor - default-constructs wrapped value
     */
    Guarded() : _value() {}

    /**
     * @brief Construct Guarded with forwarded arguments to T
     * @tparam Args Argument types to forward to T's constructor
     * @param args Arguments to forward
     */
    template<typename... Args>
    explicit Guarded(Args&&... args) : _value(std::forward<Args>(args)...)
    {
    }

    // Non-copyable (contains mutex)
    Guarded(const Guarded&) = delete;
    Guarded& operator=(const Guarded&) = delete;

    // Non-movable (mutex not movable)
    Guarded(Guarded&&) = delete;
    Guarded& operator=(Guarded&&) = delete;

    // Destructor
    ~Guarded() = default;

    /**
     * @brief Lambda-scoped mutable access
     *
     * Locks the mutex, calls func with a reference to the value,
     * then automatically unlocks when func returns. Forwards the
     * return value of func.
     *
     * @tparam F Function type: (T&) -> R
     * @param func Function to call with locked value
     * @return The return value of func
     */
    template<typename F>
    auto with(F&& func) -> decltype(auto)
    {
        std::lock_guard<Mutex> lock(_mutex);
        return std::forward<F>(func)(_value);
    }

    /**
     * @brief Lambda-scoped const access
     *
     * Locks the mutex, calls func with a const reference to the value,
     * then automatically unlocks when func returns.
     *
     * @tparam F Function type: (const T&) -> R
     * @param func Function to call with locked value
     * @return The return value of func
     */
    template<typename F>
    auto with(F&& func) const -> decltype(auto)
    {
        std::lock_guard<Mutex> lock(_mutex);
        return std::forward<F>(func)(_value);
    }

    /**
     * @brief Manual lock - returns RAII guard
     *
     * Locks the mutex and returns a Guard object that provides
     * access to the value via operator->. The lock is automatically
     * released when the Guard is destroyed.
     *
     * @return Guard holding the lock and providing access
     */
    TRLC_NODISCARD Guard lock() { return Guard(*this); }

    /**
     * @brief Manual const lock - returns const RAII guard
     *
     * @return ConstGuard holding the lock and providing const access
     */
    TRLC_NODISCARD ConstGuard lock() const { return ConstGuard(*this); }

    /**
     * @brief Try to lock without blocking
     *
     * Attempts to acquire the lock without blocking. Returns Some(Guard)
     * if successful, None if the mutex is already locked.
     *
     * @return Option<Guard> - Some if locked, None if already locked
     */
    TRLC_NODISCARD auto tryLock() -> core::Option<Guard>
    {
        std::unique_lock<Mutex> lock(_mutex, std::try_to_lock);
        if (lock.owns_lock()) {
            return core::Option<Guard>::some(Guard(*this, std::move(lock)));
        }
        return core::Option<Guard>::none();
    }

    /**
     * @brief Try to lock with timeout
     *
     * Attempts to acquire the lock, waiting up to the specified duration.
     * Returns Some(Guard) if successful within the timeout, None otherwise.
     *
     * Note: Requires Mutex to support try_lock_for (e.g., std::timed_mutex)
     *
     * @tparam Rep Duration representation type
     * @tparam Period Duration period type
     * @param timeout Maximum time to wait for the lock
     * @return Option<Guard> - Some if locked, None if timeout
     */
    template<typename Rep, typename Period>
    TRLC_NODISCARD auto tryLockFor(const std::chrono::duration<Rep, Period>& timeout)
        -> core::Option<Guard>
    {
        std::unique_lock<Mutex> lock(_mutex, timeout);
        if (lock.owns_lock()) {
            return core::Option<Guard>::some(Guard(*this, std::move(lock)));
        }
        return core::Option<Guard>::none();
    }

    /**
     * @brief RAII Guard for mutable access
     *
     * Holds a lock on the mutex and provides access to the guarded value
     * via operator->. The lock is automatically released when the Guard
     * is destroyed.
     *
     * Guards are movable but not copyable to prevent double-unlock.
     */
    class Guard
    {
      public:
        /**
         * @brief Construct Guard by locking the guarded object
         */
        explicit Guard(Guarded& guarded) : _lock(guarded._mutex), _value(&guarded._value) {}

        /**
         * @brief Construct Guard with existing lock (for tryLock)
         */
        Guard(Guarded& guarded, std::unique_lock<Mutex>&& lock)
            : _lock(std::move(lock)), _value(&guarded._value)
        {
        }

        // Non-copyable
        Guard(const Guard&) = delete;
        Guard& operator=(const Guard&) = delete;

        // Movable
        Guard(Guard&& other) noexcept : _lock(std::move(other._lock)), _value(other._value)
        {
            other._value = nullptr;
        }

        Guard& operator=(Guard&& other) noexcept
        {
            if (this != &other) {
                _lock = std::move(other._lock);
                _value = other._value;
                other._value = nullptr;
            }
            return *this;
        }

        // Destructor
        ~Guard() = default;

        /**
         * @brief Access the guarded value via pointer semantics
         * @return Pointer to the guarded value
         */
        T* operator->() noexcept { return _value; }

        /**
         * @brief Access the guarded value by reference
         * @return Reference to the guarded value
         */
        T& operator*() noexcept { return *_value; }

      private:
        std::unique_lock<Mutex> _lock;
        T* _value;
    };

    /**
     * @brief RAII Guard for const access
     *
     * Like Guard, but provides const access to the value.
     */
    class ConstGuard
    {
      public:
        /**
         * @brief Construct ConstGuard by locking the guarded object
         */
        explicit ConstGuard(const Guarded& guarded) : _lock(guarded._mutex), _value(&guarded._value)
        {
        }

        // Non-copyable
        ConstGuard(const ConstGuard&) = delete;
        ConstGuard& operator=(const ConstGuard&) = delete;

        // Movable
        ConstGuard(ConstGuard&& other) noexcept
            : _lock(std::move(other._lock)), _value(other._value)
        {
            other._value = nullptr;
        }

        ConstGuard& operator=(ConstGuard&& other) noexcept
        {
            if (this != &other) {
                _lock = std::move(other._lock);
                _value = other._value;
                other._value = nullptr;
            }
            return *this;
        }

        // Destructor
        ~ConstGuard() = default;

        /**
         * @brief Access the guarded value via pointer semantics (const)
         * @return Const pointer to the guarded value
         */
        const T* operator->() const noexcept { return _value; }

        /**
         * @brief Access the guarded value by reference (const)
         * @return Const reference to the guarded value
         */
        const T& operator*() const noexcept { return *_value; }

      private:
        mutable std::unique_lock<Mutex> _lock;
        const T* _value;
    };

  private:
    mutable Mutex _mutex;  ///< Mutex protecting the value (mutable for const methods)
    T _value;              ///< The protected value
};

}  // namespace trlc::threadsafe::sync
