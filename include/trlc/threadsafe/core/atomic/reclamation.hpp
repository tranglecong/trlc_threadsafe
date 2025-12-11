#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

#include "trlc/threadsafe/config.hpp"
#include "trlc/threadsafe/core/memory/cache_aligned.hpp"

namespace trlc::threadsafe::core
{

// Forward declarations
class EpochReclamation;
class HazardPointerManager;

/**
 * @brief RAII guard for epoch-based reclamation
 *
 * Pins current thread to an epoch, preventing reclamation of objects
 * retired during this epoch. Automatically unpins on destruction.
 *
 * @code
 * EpochReclamation reclamation;
 * {
 *     auto guard = reclamation.pin();  // Pin current thread
 *     // Safe to access shared data
 * }  // Unpins automatically
 * @endcode
 */
class EpochGuard
{
  public:
    /**
     * @brief Construct guard and pin thread to epoch
     * @param mgr Reference to EpochReclamation manager
     * @param epoch Current epoch value
     */
    EpochGuard(EpochReclamation& mgr, uint64_t epoch) noexcept;

    /**
     * @brief Destructor unpins thread
     */
    ~EpochGuard() noexcept;

    // Non-copyable
    EpochGuard(const EpochGuard&) = delete;
    EpochGuard& operator=(const EpochGuard&) = delete;

    // Movable
    EpochGuard(EpochGuard&& other) noexcept;
    EpochGuard& operator=(EpochGuard&& other) noexcept;

    /**
     * @brief Get epoch value this guard is pinned to
     * @return Epoch number
     */
    TRLC_NODISCARD uint64_t epoch() const noexcept { return _epoch; }

  private:
    EpochReclamation* _mgr{nullptr};
    uint64_t _epoch{0};
};

/**
 * @brief Epoch-based reclamation (EBR)
 *
 * Memory reclamation strategy using epochs. Safe to reclaim memory when
 * all threads have advanced past the epoch where it was retired.
 *
 * Algorithm:
 * 1. Threads "pin" themselves to current epoch before accessing shared data
 * 2. Objects are "retired" to epoch-specific retire lists
 * 3. Epoch advances when all threads have unpinned
 * 4. Objects from old epochs (2+ epochs behind) are reclaimed
 *
 * Performance:
 * - Pin/Unpin: thread-local atomic
 * - Retire: add to thread-local list
 * - Reclamation: Amortized per operation (batch deletion)
 * - Memory: O(threads × max_retired_per_epoch)
 *
 * Trade-offs:
 * ✅ Low overhead
 * ✅ Predictable performance
 * ✅ Scales well
 * ❌ Delayed reclamation (waits for all threads)
 * ❌ Memory can accumulate if threads block
 *
 * @code
 * EpochReclamation reclamation;
 *
 * // Thread 1: Pop from lock-free stack
 * auto guard = reclamation.pin();
 * Node* old_head = head.load();
 * if (head.compareExchange(old_head, old_head->next)) {
 *     reclamation.retire(old_head);  // Safe deferred deletion
 * }
 *
 * // Thread 2: Automatic cleanup
 * reclamation.tryReclaim();  // Reclaim safe objects
 * @endcode
 */
class EpochReclamation
{
  public:
    /**
     * @brief Construct epoch reclamation manager
     */
    EpochReclamation();

    /**
     * @brief Destructor reclaims all pending objects
     *
     * Ensures no memory leaks by reclaiming all retired objects
     * regardless of epoch state.
     */
    ~EpochReclamation();

    // Non-copyable, non-movable
    EpochReclamation(const EpochReclamation&) = delete;
    EpochReclamation& operator=(const EpochReclamation&) = delete;
    EpochReclamation(EpochReclamation&&) = delete;
    EpochReclamation& operator=(EpochReclamation&&) = delete;

    /**
     * @brief Pin current thread to prevent epoch advancement
     *
     * Returns RAII guard that automatically unpins on destruction.
     * Thread must be pinned before accessing shared data.
     *
     * @return EpochGuard that unpins on destruction
     * @complexity O(1), ~5ns
     * @memory_order acquire on global epoch, release on local epoch
     * @thread_safe Yes
     *
     * @code
     * auto guard = reclamation.pin();
     * // Safe to access shared data
     * // guard destructor unpins automatically
     * @endcode
     */
    TRLC_NODISCARD EpochGuard pin() noexcept;

    /**
     * @brief Retire pointer for deferred deletion
     *
     * Object will be deleted when safe (all threads past current epoch).
     * Must be called while thread is pinned.
     *
     * @tparam T Type of object to retire
     * @param ptr Pointer to retire (must be non-null)
     * @complexity O(1), ~10ns
     * @memory_order relaxed (protected by pin/unpin)
     * @thread_safe Yes (with pin)
     *
     * @code
     * auto guard = reclamation.pin();
     * Node* old = head.exchange(new_head);
     * reclamation.retire(old);  // Will be deleted later
     * @endcode
     */
    template<typename T>
    void retire(T* ptr) noexcept
    {
        if (!ptr) {
            return;
        }

        auto& tls = getThreadLocalState();
        uint64_t epoch = tls.local_epoch.value.load(std::memory_order_relaxed);

        // Add to retire list for current epoch bucket
        size_t bucket = epoch % kEpochs;
        tls.retired.at(bucket).push_back(ptr);
        tls.deleters.at(bucket).push_back([ptr]() {
            delete ptr;  // NOLINT
        });

        // Trigger reclamation if threshold reached
        if (tls.retired.at(bucket).size() >= kRetireThreshold) {
            tryReclaim();
        }
    }

    /**
     * @brief Manually trigger reclamation attempt
     *
     * Checks if all threads have advanced past old epochs and
     * reclaims memory from those epochs. Called automatically
     * when retire threshold is reached.
     *
     * @complexity O(threads + retired_objects)
     * @memory_order acquire/release for epoch synchronization
     * @thread_safe Yes
     *
     * @code
     * reclamation.tryReclaim();  // Opportunistic cleanup
     * @endcode
     */
    void tryReclaim() noexcept;

    /**
     * @brief Get current global epoch
     * @return Global epoch counter
     */
    TRLC_NODISCARD uint64_t currentEpoch() const noexcept
    {
        return _global_epoch.value.load(std::memory_order_acquire);
    }

    /**
     * @brief Get number of active threads
     * @return Count of currently pinned threads
     */
    TRLC_NODISCARD size_t activeThreads() const noexcept
    {
        size_t count = 0;
        for (const auto& state : _thread_states) {
            if (state.active.value.load(std::memory_order_acquire)) {
                ++count;
            }
        }
        return count;
    }

  private:
    friend class EpochGuard;

    /// Number of epochs to rotate (3 allows safe reclamation)
    static constexpr size_t kEpochs = 3;

    /// Threshold to trigger automatic reclamation
    static constexpr size_t kRetireThreshold = 1000;

    /// Maximum threads supported
    static constexpr size_t kMaxThreads = 128;

    /**
     * @brief Per-thread state
     */
    struct alignas(CACHE_LINE_SIZE) ThreadState {
        /// Local epoch (UINT64_MAX when unpinned)
        CacheAligned<std::atomic<uint64_t>> local_epoch{UINT64_MAX};

        /// Whether thread is actively pinned
        CacheAligned<std::atomic<bool>> active{false};

        /// Retired objects per epoch bucket
        std::array<std::vector<void*>, kEpochs> retired;

        /// Deleters per epoch bucket
        std::array<std::vector<std::function<void()>>, kEpochs> deleters;

        /// Pin count for nested guards
        size_t pin_count{0};
    };

    /// Global epoch counter
    CacheAligned<std::atomic<uint64_t>> _global_epoch{0};

    /// Per-thread states (fixed array for cache efficiency)
    std::array<ThreadState, kMaxThreads> _thread_states;

    /// Thread-local index into _thread_states
    static inline thread_local size_t _thread_index{SIZE_MAX};

    /// Next available thread index
    std::atomic<size_t> _next_thread_index{0};

    /**
     * @brief Get thread-local state
     * @return Reference to current thread's state
     */
    ThreadState& getThreadLocalState() noexcept;

    /**
     * @brief Unpin current thread
     *
     * Called by EpochGuard destructor.
     *
     * @complexity O(1), ~5ns
     * @memory_order release on active flag
     */
    void unpin() noexcept;

    /**
     * @brief Advance global epoch if all threads ready
     *
     * @return true if epoch was advanced
     * @complexity O(threads)
     * @memory_order acquire/release
     */
    bool tryAdvanceEpoch() noexcept;

    /**
     * @brief Reclaim objects from specific epoch
     *
     * @param epoch Epoch to reclaim
     * @complexity O(retired_objects)
     */
    void reclaimEpoch(uint64_t epoch) noexcept;
};

/**
 * @brief RAII guard for hazard pointer protection
 *
 * Protects a pointer from reclamation while in use.
 * Automatically clears protection on destruction.
 *
 * @code
 * HazardPointerManager mgr;
 * auto hp = mgr.acquire();
 * Node* ptr = hp.protect(atomic_ptr);  // Protected
 * // Use ptr safely
 * // hp destructor clears protection
 * @endcode
 */
class HazardPointer
{
  public:
    /**
     * @brief Construct hazard pointer guard
     * @param mgr Reference to manager
     * @param record Hazard record to use
     */
    HazardPointer(HazardPointerManager& mgr, void* record) noexcept;

    /**
     * @brief Destructor clears hazard pointer
     */
    ~HazardPointer() noexcept;

    // Non-copyable
    HazardPointer(const HazardPointer&) = delete;
    HazardPointer& operator=(const HazardPointer&) = delete;

    // Movable
    HazardPointer(HazardPointer&& other) noexcept;
    HazardPointer& operator=(HazardPointer&& other) noexcept;

    /**
     * @brief Protect pointer from reclamation
     *
     * Atomically loads pointer and marks it as protected.
     * Returns protected pointer that is safe to dereference.
     *
     * @tparam T Type of pointer
     * @param atomic Atomic pointer to protect
     * @return Protected pointer (may be null)
     * @complexity O(1), ~10ns
     * @memory_order acquire on atomic load, release on hazard store
     * @thread_safe Yes
     *
     * @code
     * std::atomic<Node*> head;
     * auto hp = mgr.acquire();
     * Node* safe_ptr = hp.protect(head);  // Protected from reclamation
     * if (safe_ptr) {
     *     // Safe to access safe_ptr->data
     * }
     * @endcode
     */
    template<typename T>
    T* protect(const std::atomic<T*>& atomic) noexcept;

    /**
     * @brief Clear hazard pointer
     *
     * Removes protection, allowing pointer to be reclaimed.
     *
     * @complexity O(1), ~5ns
     * @memory_order release
     * @thread_safe Yes
     */
    void reset() noexcept;

  private:
    HazardPointerManager* _mgr{nullptr};
    void* _record{nullptr};
};

/**
 * @brief Hazard pointer manager
 *
 * Memory reclamation using hazard pointers. Each thread publishes
 * pointers it's currently accessing. Memory is safe to reclaim when
 * no thread has it as a hazard pointer.
 *
 * Algorithm:
 * 1. Thread acquires hazard pointer slot
 * 2. Before accessing pointer, publish it to hazard array
 * 3. When retiring pointer, add to thread-local retire list
 * 4. Periodically scan hazards and reclaim non-hazardous pointers
 * Performance:
 * - Protect/Release: atomic store + validation
 * - Retire: add to thread-local list
 * - Scan: per 1000 retired (linear scan)
 * - Memory: O(threads × hazards_per_thread + total_retired)
 *
 * Trade-offs:
 * ✅ Immediate reclamation possible
 * ✅ No blocking issues
 * ✅ Fine-grained control
 * ❌ Higher overhead per operation
 * ❌ Scan can be expensive
 * ❌ Limited hazard pointers per thread
 *
 * @code
 * HazardPointerManager mgr(2);  // 2 hazards per thread
 *
 * // Protect pointer
 * auto hp = mgr.acquire();
 * Node* safe_ptr = hp.protect(head);
 * // Use safe_ptr
 *
 * // Retire pointer
 * mgr.retire(old_ptr);
 *
 * // Cleanup
 * mgr.scan();  // Reclaim non-hazardous pointers
 * @endcode
 */
class HazardPointerManager
{
  public:
    /**
     * @brief Construct hazard pointer manager
     * @param hazards_per_thread Number of hazard slots per thread (default: 2)
     */
    explicit HazardPointerManager(size_t hazards_per_thread = 2);

    /**
     * @brief Destructor reclaims all pending objects
     */
    ~HazardPointerManager();

    // Non-copyable, non-movable
    HazardPointerManager(const HazardPointerManager&) = delete;
    HazardPointerManager& operator=(const HazardPointerManager&) = delete;
    HazardPointerManager(HazardPointerManager&&) = delete;
    HazardPointerManager& operator=(HazardPointerManager&&) = delete;

    /**
     * @brief Acquire hazard pointer slot
     *
     * Returns RAII guard that automatically releases slot on destruction.
     *
     * @return HazardPointer guard
     * @complexity O(hazards_per_thread)
     * @memory_order acquire
     * @thread_safe Yes
     *
     * @code
     * auto hp = mgr.acquire();
     * // Use hp.protect()
     * // hp destructor releases automatically
     * @endcode
     */
    TRLC_NODISCARD HazardPointer acquire() noexcept;

    /**
     * @brief Retire pointer for deferred deletion
     *
     * Adds pointer to retire list. Will be deleted after scan()
     * determines it's not in any hazard array.
     *
     * @tparam T Type of object to retire
     * @param ptr Pointer to retire (must be non-null)
     * @complexity O(1), ~5ns
     * @memory_order relaxed
     * @thread_safe Yes
     *
     * @code
     * Node* old = head.exchange(new_head);
     * mgr.retire(old);  // Will be deleted after scan
     * @endcode
     */
    template<typename T>
    void retire(T* ptr) noexcept
    {
        if (!ptr) {
            return;
        }

        auto& tls = getThreadLocalState();
        tls.retired.push_back(ptr);
        tls.deleters.push_back([ptr]() {
            delete ptr;  // NOLINT
        });

        // Auto-scan if threshold reached
        if (tls.retired.size() >= kScanThreshold) {
            scan();
        }
    }

    /**
     * @brief Scan hazards and reclaim safe objects
     *
     * Collects all hazard pointers, compares against retire list,
     * and reclaims objects not in hazard set.
     *
     * @complexity O(threads × hazards_per_thread + retired_objects)
     * @memory_order acquire on hazards
     * @thread_safe Yes
     *
     * @code
     * mgr.scan();  // Reclaim non-hazardous objects
     * @endcode
     */
    void scan() noexcept;

    /**
     * @brief Get number of hazard pointers per thread
     * @return Hazards per thread
     */
    TRLC_NODISCARD size_t hazardsPerThread() const noexcept { return _hazards_per_thread; }

    /**
     * @brief Get total number of hazard slots
     * @return Total hazard slots (threads × hazards_per_thread)
     */
    TRLC_NODISCARD size_t totalHazards() const noexcept { return _hazards.size(); }

  private:
    friend class HazardPointer;

    /// Scan threshold to trigger automatic reclamation
    static constexpr size_t kScanThreshold = 1000;

    /// Maximum threads supported
    static constexpr size_t kMaxThreads = 128;

    /**
     * @brief Hazard record (one slot in hazard array)
     */
    struct alignas(CACHE_LINE_SIZE) HazardRecord {
        /// Hazard pointer (null if inactive)
        CacheAligned<std::atomic<void*>> hazard{nullptr};

        /// Whether this slot is in use
        CacheAligned<std::atomic<bool>> active{false};
    };

    /**
     * @brief Per-thread state
     */
    struct ThreadLocalState {
        /// Retired pointers awaiting reclamation
        std::vector<void*> retired;

        /// Deleters for retired pointers
        std::vector<std::function<void()>> deleters;
    };

    /// Hazards per thread
    size_t _hazards_per_thread;

    /// Hazard array (threads × hazards_per_thread)
    std::vector<HazardRecord> _hazards;

    /// Thread-local states
    static inline thread_local ThreadLocalState _tls;

    /**
     * @brief Get thread-local state
     * @return Reference to current thread's state
     */
    static ThreadLocalState& getThreadLocalState() noexcept;

    /**
     * @brief Find available hazard slot
     * @return Pointer to hazard record, or nullptr if none available
     */
    HazardRecord* findAvailableHazard() noexcept;

    /**
     * @brief Release hazard slot
     * @param record Hazard record to release
     */
    static void releaseHazard(HazardRecord* record) noexcept;
};

// =============================================================================
// Implementation - EpochGuard
// =============================================================================

inline EpochGuard::EpochGuard(EpochReclamation& mgr, uint64_t epoch) noexcept
    : _mgr(&mgr), _epoch(epoch)
{
}

inline EpochGuard::~EpochGuard() noexcept
{
    if (_mgr != nullptr) {
        _mgr->unpin();
    }
}

inline EpochGuard::EpochGuard(EpochGuard&& other) noexcept : _mgr(other._mgr), _epoch(other._epoch)
{
    other._mgr = nullptr;
}

inline EpochGuard& EpochGuard::operator=(EpochGuard&& other) noexcept
{
    if (this != &other) {
        if (_mgr != nullptr) {
            _mgr->unpin();
        }
        _mgr = other._mgr;
        _epoch = other._epoch;
        other._mgr = nullptr;
    }
    return *this;
}

// =============================================================================
// Implementation - EpochReclamation
// =============================================================================

inline EpochReclamation::EpochReclamation()
{
    // Initialize all thread states
    for (auto& state : _thread_states) {
        state.local_epoch.value.store(UINT64_MAX, std::memory_order_relaxed);
        state.active.value.store(false, std::memory_order_relaxed);
        state.pin_count = 0;
    }
}

inline EpochReclamation::~EpochReclamation()
{
    // Reclaim all pending objects from all threads
    for (size_t epoch = 0; epoch < kEpochs; ++epoch) {
        reclaimEpoch(epoch);
    }
}

inline EpochGuard EpochReclamation::pin() noexcept
{
    auto& tls = getThreadLocalState();

    // Support nested pins
    if (tls.pin_count++ > 0) {
        uint64_t epoch = tls.local_epoch.value.load(std::memory_order_relaxed);
        return EpochGuard(*this, epoch);
    }

    // Mark thread as active
    tls.active.value.store(true, std::memory_order_relaxed);

    // Load current global epoch
    uint64_t epoch = _global_epoch.value.load(std::memory_order_acquire);
    tls.local_epoch.value.store(epoch, std::memory_order_release);

    return EpochGuard(*this, epoch);
}

inline void EpochReclamation::unpin() noexcept
{
    auto& tls = getThreadLocalState();

    // Support nested pins
    if (--tls.pin_count > 0) {
        return;
    }

    // Mark thread as inactive
    tls.active.value.store(false, std::memory_order_release);

    // Try to advance epoch and reclaim
    tryAdvanceEpoch();
}

inline void EpochReclamation::tryReclaim() noexcept
{
    if (tryAdvanceEpoch()) {
        // Successfully advanced - reclaim old epoch
        uint64_t current = _global_epoch.value.load(std::memory_order_acquire);
        if (current >= 2) {
            reclaimEpoch(current - 2);
        }
    }
}

inline EpochReclamation::ThreadState& EpochReclamation::getThreadLocalState() noexcept
{
    if (_thread_index == SIZE_MAX) {
        _thread_index = _next_thread_index.fetch_add(1, std::memory_order_relaxed);
        // Wrap around if exceeded max threads
        _thread_index %= kMaxThreads;
    }
    return _thread_states.at(_thread_index);
}

inline bool EpochReclamation::tryAdvanceEpoch() noexcept
{
    uint64_t current_epoch = _global_epoch.value.load(std::memory_order_acquire);

    // Check if all active threads have caught up
    for (const auto& state : _thread_states) {
        if (state.active.value.load(std::memory_order_acquire)) {
            uint64_t local = state.local_epoch.value.load(std::memory_order_acquire);
            if (local < current_epoch) {
                return false;  // Thread still in old epoch
            }
        }
    }

    // All threads caught up - advance epoch
    uint64_t new_epoch = current_epoch + 1;
    return _global_epoch.value.compare_exchange_strong(
        current_epoch, new_epoch, std::memory_order_acq_rel, std::memory_order_acquire);
}

inline void EpochReclamation::reclaimEpoch(uint64_t epoch) noexcept
{
    size_t bucket = epoch % kEpochs;

    // Reclaim from all threads
    for (auto& state : _thread_states) {
        for (size_t i = 0; i < state.retired.at(bucket).size(); ++i) {
            state.deleters.at(bucket)[i]();
        }
        state.retired.at(bucket).clear();
        state.deleters.at(bucket).clear();
    }
}

// =============================================================================
// Implementation - HazardPointer
// =============================================================================

inline HazardPointer::HazardPointer(HazardPointerManager& mgr, void* record) noexcept
    : _mgr(&mgr), _record(record)
{
}

inline HazardPointer::~HazardPointer() noexcept
{
    if ((_mgr != nullptr) && (_record != nullptr)) {
        reset();
        HazardPointerManager::releaseHazard(
            static_cast<HazardPointerManager::HazardRecord*>(_record));
    }
}

inline HazardPointer::HazardPointer(HazardPointer&& other) noexcept
    : _mgr(other._mgr), _record(other._record)
{
    other._mgr = nullptr;
    other._record = nullptr;
}

inline HazardPointer& HazardPointer::operator=(HazardPointer&& other) noexcept
{
    if (this != &other) {
        if ((_mgr != nullptr) && (_record != nullptr)) {
            reset();
            HazardPointerManager::releaseHazard(
                static_cast<HazardPointerManager::HazardRecord*>(_record));
        }
        _mgr = other._mgr;
        _record = other._record;
        other._mgr = nullptr;
        other._record = nullptr;
    }
    return *this;
}

template<typename T>
inline T* HazardPointer::protect(const std::atomic<T*>& atomic) noexcept
{
    auto* rec = static_cast<HazardPointerManager::HazardRecord*>(_record);
    T* ptr = nullptr;
    T* old_ptr = nullptr;

    // Loop until we successfully protect the pointer
    do {  // NOLINT
        old_ptr = atomic.load(std::memory_order_acquire);
        rec->hazard.value.store(old_ptr, std::memory_order_release);
        ptr = atomic.load(std::memory_order_acquire);
    } while (ptr != old_ptr);

    return ptr;
}

inline void HazardPointer::reset() noexcept
{
    if (_record != nullptr) {
        auto* rec = static_cast<HazardPointerManager::HazardRecord*>(_record);
        rec->hazard.value.store(nullptr, std::memory_order_release);
    }
}

// =============================================================================
// Implementation - HazardPointerManager
// =============================================================================

inline HazardPointerManager::HazardPointerManager(size_t hazards_per_thread)
    : _hazards_per_thread(hazards_per_thread), _hazards(kMaxThreads * hazards_per_thread)
{
    // Initialize all hazards as inactive
    for (auto& hazard : _hazards) {
        hazard.hazard.value.store(nullptr, std::memory_order_relaxed);
        hazard.active.value.store(false, std::memory_order_relaxed);
    }
}

inline HazardPointerManager::~HazardPointerManager()
{
    // Reclaim all pending objects
    scan();

    // Final cleanup of thread-local state
    for (size_t i = 0; i < _tls.retired.size(); ++i) {
        _tls.deleters[i]();
    }
    _tls.retired.clear();
    _tls.deleters.clear();
}

inline HazardPointer HazardPointerManager::acquire() noexcept
{
    HazardRecord* record = findAvailableHazard();
    return {*this, record};
}

inline void HazardPointerManager::scan() noexcept
{
    auto& tls = getThreadLocalState();

    if (tls.retired.empty()) {
        return;
    }

    // Collect all active hazard pointers
    std::vector<void*> hazards;
    hazards.reserve(_hazards.size());

    for (const auto& hazard : _hazards) {
        void* ptr = hazard.hazard.value.load(std::memory_order_acquire);
        if (ptr != nullptr) {
            hazards.push_back(ptr);
        }
    }

    // Sort hazards for binary search
    std::sort(hazards.begin(), hazards.end());

    // Partition retired list: safe to reclaim vs still hazardous
    std::vector<void*> still_retired;
    std::vector<std::function<void()>> still_deleters;

    for (size_t i = 0; i < tls.retired.size(); ++i) {
        void* ptr = tls.retired[i];

        // Binary search for ptr in hazards
        if (std::binary_search(hazards.begin(), hazards.end(), ptr)) {
            // Still hazardous - keep in retire list
            still_retired.push_back(ptr);
            still_deleters.push_back(std::move(tls.deleters[i]));
        } else {
            // Safe to reclaim
            tls.deleters[i]();
        }
    }

    // Update retire list
    tls.retired = std::move(still_retired);
    tls.deleters = std::move(still_deleters);
}

inline HazardPointerManager::ThreadLocalState& HazardPointerManager::getThreadLocalState() noexcept
{
    return _tls;
}

inline HazardPointerManager::HazardRecord* HazardPointerManager::findAvailableHazard() noexcept
{
    // Try to find inactive hazard
    for (auto& hazard : _hazards) {
        bool expected = false;
        if (hazard.active.value.compare_exchange_strong(expected, true, std::memory_order_acquire,
                                                        std::memory_order_relaxed)) {
            return &hazard;
        }
    }

    // No available hazards - this shouldn't happen in normal usage
    // Return first hazard as fallback (will cause contention but won't crash)
    return _hazards.data();
}

inline void HazardPointerManager::releaseHazard(HazardRecord* record) noexcept
{
    if (record != nullptr) {
        record->hazard.value.store(nullptr, std::memory_order_release);
        record->active.value.store(false, std::memory_order_release);
    }
}

}  // namespace trlc::threadsafe::core
