#pragma once

#include <mutex>
#include <shared_mutex>
#include <utility>

#include "trlc/threadsafe/config.hpp"

namespace trlc::threadsafe::sync
{

/**
 * @brief RwGuarded<T> - Reader-writer synchronized access to data
 *
 * RwGuarded wraps a value T and a shared_mutex, providing safe concurrent
 * read access with exclusive write access. Multiple readers can access
 * simultaneously, but writers have exclusive access.
 *
 * Use RwGuarded when:
 * - Read operations vastly outnumber writes
 * - Read operations are frequent and performance-critical
 * - Write operations are rare and can tolerate slightly higher overhead
 *
 * Design:
 * - Uses std::shared_mutex for reader-writer semantics
 * - withRead() - lambda-scoped read access (shared lock)
 * - withWrite() - lambda-scoped write access (exclusive lock)
 * - lockRead() - manual read guard (shared lock)
 * - lockWrite() - manual write guard (exclusive lock)
 * - Member variables: _mutex (mutable), _value
 *
 * Guards:
 * - ReadGuard: holds std::shared_lock for concurrent reads
 * - WriteGuard: holds std::unique_lock for exclusive writes
 * - Both guards are movable but not copyable
 *
 * Example:
 * @code
 * RwGuarded<std::unordered_map<std::string, int>> cache;
 *
 * // Multiple readers can access concurrently
 * std::thread reader1([&] {
 *     cache.withRead([](const auto& map) {
 *         auto it = map.find("key");
 *         // Read operations...
 *     });
 * });
 *
 * std::thread reader2([&] {
 *     cache.withRead([](const auto& map) {
 *         // Another concurrent read
 *     });
 * });
 *
 * // Writer excludes all readers
 * std::thread writer([&] {
 *     cache.withWrite([](auto& map) {
 *         map["key"] = 42;  // Exclusive access
 *     });
 * });
 *
 * // Manual locking with guards
 * {
 *     auto read_guard = cache.lockRead();
 *     auto value = read_guard->at("key");
 * }  // Shared lock released
 *
 * {
 *     auto write_guard = cache.lockWrite();
 *     (*write_guard)["key"] = 100;
 * }  // Exclusive lock released
 * @endcode
 *
 * @tparam T The type of data to protect
 */
template<typename T>
class RwGuarded
{
  public:
    // Forward declarations
    class ReadGuard;
    class WriteGuard;

    /**
     * @brief Default constructor - default-constructs wrapped value
     */
    RwGuarded() : _value() {}

    /**
     * @brief Construct RwGuarded with forwarded arguments to T
     * @tparam Args Argument types to forward to T's constructor
     * @param args Arguments to forward
     */
    template<typename... Args>
    explicit RwGuarded(Args&&... args) : _value(std::forward<Args>(args)...)
    {
    }

    // Non-copyable (contains mutex)
    RwGuarded(const RwGuarded&) = delete;
    RwGuarded& operator=(const RwGuarded&) = delete;

    // Non-movable (mutex not movable)
    RwGuarded(RwGuarded&&) = delete;
    RwGuarded& operator=(RwGuarded&&) = delete;

    // Destructor
    ~RwGuarded() = default;

    /**
     * @brief Lambda-scoped read access (shared lock)
     *
     * Acquires a shared lock, allowing multiple concurrent readers.
     * Calls func with a const reference to the value, then automatically
     * releases the lock when func returns.
     *
     * @tparam F Function type: (const T&) -> R
     * @param func Function to call with read-locked value
     * @return The return value of func
     */
    template<typename F>
    auto withRead(F&& func) const -> decltype(auto)
    {
        std::shared_lock<std::shared_mutex> lock(_mutex);
        return std::forward<F>(func)(_value);
    }

    /**
     * @brief Lambda-scoped write access (exclusive lock)
     *
     * Acquires an exclusive lock, blocking all readers and other writers.
     * Calls func with a mutable reference to the value, then automatically
     * releases the lock when func returns.
     *
     * @tparam F Function type: (T&) -> R
     * @param func Function to call with write-locked value
     * @return The return value of func
     */
    template<typename F>
    auto withWrite(F&& func) -> decltype(auto)
    {
        std::unique_lock<std::shared_mutex> lock(_mutex);
        return std::forward<F>(func)(_value);
    }

    /**
     * @brief Manual read lock - returns RAII read guard
     *
     * Acquires a shared lock and returns a ReadGuard that provides
     * const access to the value via operator->. Multiple ReadGuards
     * can exist simultaneously. The lock is automatically released
     * when the ReadGuard is destroyed.
     *
     * @return ReadGuard holding shared lock and providing const access
     */
    TRLC_NODISCARD ReadGuard lockRead() const { return ReadGuard(*this); }

    /**
     * @brief Manual write lock - returns RAII write guard
     *
     * Acquires an exclusive lock and returns a WriteGuard that provides
     * mutable access to the value via operator->. Only one WriteGuard
     * can exist at a time. The lock is automatically released when the
     * WriteGuard is destroyed.
     *
     * @return WriteGuard holding exclusive lock and providing mutable access
     */
    TRLC_NODISCARD WriteGuard lockWrite() { return WriteGuard(*this); }

    /**
     * @brief RAII ReadGuard for shared read access
     *
     * Holds a shared_lock on the mutex and provides const access to the
     * guarded value via operator->. Multiple ReadGuards can coexist,
     * allowing concurrent reads.
     *
     * ReadGuards are movable but not copyable to prevent lock complications.
     */
    class ReadGuard
    {
      public:
        /**
         * @brief Construct ReadGuard by acquiring shared lock
         */
        explicit ReadGuard(const RwGuarded& guarded)
            : _lock(guarded._mutex), _value(&guarded._value)
        {
        }

        // Non-copyable
        ReadGuard(const ReadGuard&) = delete;
        ReadGuard& operator=(const ReadGuard&) = delete;

        // Movable
        ReadGuard(ReadGuard&& other) noexcept : _lock(std::move(other._lock)), _value(other._value)
        {
            other._value = nullptr;
        }

        ReadGuard& operator=(ReadGuard&& other) noexcept
        {
            if (this != &other) {
                _lock = std::move(other._lock);
                _value = other._value;
                other._value = nullptr;
            }
            return *this;
        }

        // Destructor
        ~ReadGuard() = default;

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
        std::shared_lock<std::shared_mutex> _lock;
        const T* _value;
    };

    /**
     * @brief RAII WriteGuard for exclusive write access
     *
     * Holds a unique_lock on the mutex and provides mutable access to the
     * guarded value via operator->. Only one WriteGuard can exist at a time,
     * ensuring exclusive access for modifications.
     *
     * WriteGuards are movable but not copyable to prevent double-unlock.
     */
    class WriteGuard
    {
      public:
        /**
         * @brief Construct WriteGuard by acquiring exclusive lock
         */
        explicit WriteGuard(RwGuarded& guarded) : _lock(guarded._mutex), _value(&guarded._value) {}

        // Non-copyable
        WriteGuard(const WriteGuard&) = delete;
        WriteGuard& operator=(const WriteGuard&) = delete;

        // Movable
        WriteGuard(WriteGuard&& other) noexcept
            : _lock(std::move(other._lock)), _value(other._value)
        {
            other._value = nullptr;
        }

        WriteGuard& operator=(WriteGuard&& other) noexcept
        {
            if (this != &other) {
                _lock = std::move(other._lock);
                _value = other._value;
                other._value = nullptr;
            }
            return *this;
        }

        // Destructor
        ~WriteGuard() = default;

        /**
         * @brief Access the guarded value via pointer semantics (mutable)
         * @return Pointer to the guarded value
         */
        T* operator->() noexcept { return _value; }

        /**
         * @brief Access the guarded value by reference (mutable)
         * @return Reference to the guarded value
         */
        T& operator*() noexcept { return *_value; }

      private:
        std::unique_lock<std::shared_mutex> _lock;
        T* _value;
    };

  private:
    mutable std::shared_mutex _mutex;  ///< Shared mutex protecting the value
    T _value;                          ///< The protected value
};

}  // namespace trlc::threadsafe::sync
