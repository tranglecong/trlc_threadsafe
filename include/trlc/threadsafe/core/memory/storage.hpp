#pragma once

#include <trlc/threadsafe/config.hpp>
#include <trlc/threadsafe/core/memory/cache_aligned.hpp>
#include <trlc/threadsafe/core/platform.hpp>

#include <atomic>
#include <cstddef>
#include <functional>
#include <new>
#include <type_traits>

namespace trlc::threadsafe::core
{

// ============================================================================
// NodeStorage<T> - Pool-based node allocation for intrusive data structures
// ============================================================================

/**
 * @brief Pool-based storage for intrusive linked structures
 *
 * NodeStorage manages a free list of nodes for lock-free data structures like
 * stacks and queues. Each node contains:
 * - Aligned storage for T (not constructed by default)
 * - Atomic next pointer for intrusive linking
 *
 * This is designed for lock-free algorithms that require:
 * - Fast allocation/deallocation (no malloc overhead)
 * - ABA-safe node recycling
 * - Intrusive linking (nodes own their next pointers)
 *
 * @tparam T Element type stored in node
 *
 * @par Design Rationale
 * **Why Intrusive?**
 * - Zero allocation overhead during push/pop
 * - Cache-friendly: data and pointer co-located
 * - Lock-free friendly: atomic next pointer
 *
 * **Why Aligned Storage?**
 * - Manual lifetime management: construct on allocation, destroy on deallocation
 * - Allows reusing node memory without destroying T
 * - Compatible with placement new
 *
 * @par Thread Safety
 * NodeStorage itself is NOT thread-safe. Concurrent allocation requires:
 * - Lock-free free list (using AtomicPtr + TaggedPtr)
 * - External synchronization
 * - Per-thread pools (recommended)
 *
 * @par Memory Management
 * - Pre-allocated pool: nodes allocated upfront, recycled via free list
 * - Dynamic pool: nodes allocated on demand, returned to free list
 * - Hybrid: pre-allocate common case, overflow to malloc
 *
 * @par Performance Characteristics
 * - Allocation: O(1) - pop from free list (~5ns)
 * - Deallocation: O(1) - push to free list (~5ns)
 * - Memory: sizeof(T) + sizeof(Node*) + alignment padding per node
 *
 * @par Example: Lock-Free Stack
 * @code
 * template<typename T>
 * class LockFreeStack {
 *     using Node = NodeStorage<T>::Node;
 *     NodeStorage<T> storage_;
 *     AtomicPtr<Node> head_;
 *
 * public:
 *     void push(T value) {
 *         Node* node = storage_.allocate();
 *         node->construct(std::move(value));
 *
 *         Node* old_head = head_.load(memory_order_relaxed);
 *         do {
 *             node->next.store(old_head, memory_order_relaxed);
 *         } while (!head_.compareExchangeWeak(
 *             old_head, node,
 *             memory_order_release, memory_order_relaxed));
 *     }
 * };
 * @endcode
 *
 * @see LockFreeStack, MPSCQueue, TaggedPtr
 */
template<typename T>
class NodeStorage
{
  public:
    /**
     * @brief Node with aligned storage for T and atomic next pointer
     *
     * This is the fundamental building block for intrusive linked structures.
     * The node owns the next pointer, enabling lock-free linking.
     */
    struct Node {
        // Aligned storage for T (not constructed by default)
        alignas(T) std::byte storage[sizeof(T)]{};  // NOLINT

        // Atomic next pointer for intrusive linking
        std::atomic<Node*> next{nullptr};

        /**
         * @brief Get pointer to stored value
         * @return Pointer to T (may be unconstructed!)
         *
         * @warning Only call after construct(), before destroy()
         * @warning std::launder is required for strict aliasing
         */
        TRLC_NODISCARD T* ptr() noexcept
        {
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
            return std::launder(reinterpret_cast<T*>(storage));
        }

        /**
         * @brief Get const pointer to stored value
         * @return Const pointer to T
         */
        TRLC_NODISCARD const T* ptr() const noexcept
        {
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
            return std::launder(reinterpret_cast<const T*>(storage));
        }

        /**
         * @brief Construct T in-place with perfect forwarding
         * @tparam Args Argument types
         * @param args Arguments forwarded to T's constructor
         *
         * @par Example
         * @code
         * Node* node = allocate();
         * node->construct(42, "hello");  // Constructs T(42, "hello")
         * @endcode
         */
        template<typename... Args>
        void construct(Args&&... args)
        {
            new (storage) T(std::forward<Args>(args)...);
        }

        /**
         * @brief Destroy T (calls destructor)
         *
         * @par Exception Safety
         * Noexcept if T's destructor is noexcept
         */
        void destroy() noexcept(std::is_nothrow_destructible_v<T>) { ptr()->~T(); }
    };

    // ========================================================================
    // Constructors
    // ========================================================================

    /**
     * @brief Default constructor - creates empty storage
     */
    NodeStorage() noexcept : _free_list(nullptr) {}

    /**
     * @brief Destructor - deallocates all nodes
     *
     * @warning Does NOT call destroy() on nodes
     * @warning Caller must ensure all T values are destroyed
     */
    ~NodeStorage() noexcept
    {
        Node* current = _free_list.load(std::memory_order_relaxed);
        while (current != nullptr) {
            Node* next = current->next.load(std::memory_order_relaxed);
            delete current;  // NOLINT
            current = next;
        }
    }

    /**
     * @brief Deleted copy constructor
     */
    NodeStorage(const NodeStorage&) = delete;

    /**
     * @brief Deleted copy assignment
     */
    NodeStorage& operator=(const NodeStorage&) = delete;

    /**
     * @brief Deleted move constructor
     */
    NodeStorage(NodeStorage&&) = delete;

    /**
     * @brief Deleted move assignment
     */
    NodeStorage& operator=(NodeStorage&&) = delete;

    // ========================================================================
    // Allocation
    // ========================================================================

    /**
     * @brief Allocate a node from free list or heap
     * @return Pointer to uninitialized node (call construct() before use)
     *
     * @throws std::bad_alloc if allocation fails
     *
     * @par Performance
     * - Free list hit: O(1) ~5ns (atomic pop)
     * - Free list miss: O(1) ~100ns (malloc)
     */
    TRLC_NODISCARD Node* allocate()
    {
        // Try to pop from free list
        Node* node = _free_list.load(std::memory_order_acquire);
        while (node != nullptr) {
            Node* next = node->next.load(std::memory_order_relaxed);
            if (_free_list.compare_exchange_weak(node, next, std::memory_order_release,
                                                 std::memory_order_acquire)) {
                // Successfully popped from free list
                node->next.store(nullptr, std::memory_order_relaxed);
                return node;
            }
            // CAS failed, retry with updated node
        }

        // Free list empty, allocate new node
        return new Node();  // NOLINT
    }

    /**
     * @brief Deallocate node back to free list
     * @param node Pointer to node (must have been allocated by this storage)
     *
     * @warning Caller must call destroy() before deallocate()
     * @warning node must not be nullptr
     *
     * @par Performance
     * O(1) ~5ns (atomic push to free list)
     */
    void deallocate(Node* node) noexcept
    {
        TRLC_ASSERT(node != nullptr, "Cannot deallocate nullptr");

        // Push to free list
        Node* old_head = _free_list.load(std::memory_order_relaxed);
        do {  // NOLINT
            node->next.store(old_head, std::memory_order_relaxed);
        } while (!_free_list.compare_exchange_weak(old_head, node, std::memory_order_release,
                                                   std::memory_order_relaxed));
    }

  private:
    // Free list head (lock-free stack of available nodes)
    std::atomic<Node*> _free_list;
};

// ============================================================================
// ShardedStorage<T, Shards> - Sharded storage for reduced contention
// ============================================================================

/**
 * @brief Sharded storage to reduce lock contention
 *
 * ShardedStorage distributes data across multiple cache-aligned shards,
 * reducing contention by allowing concurrent access to different shards.
 * This is the foundation for scalable concurrent containers.
 *
 * @tparam T Type stored in each shard
 * @tparam Shards Number of shards (MUST be power of 2, default 16)
 *
 * @par Thread Safety
 * ShardedStorage itself provides no synchronization. Each shard should:
 * - Have its own lock (e.g., std::mutex per shard)
 * - Use lock-free structures (e.g., AtomicPtr per shard)
 * - Employ external coordination
 *
 * @par Performance Characteristics
 * - Shard selection: O(1) (hash + AND)
 * - Memory: Shards × (sizeof(T) + CACHE_LINE_SIZE padding)
 * - Contention: 1/Shards of single-shard (16x with default)
 *
 * @par Example: Concurrent Hash Map
 * @code
 * template<typename K, typename V>
 * class ConcurrentMap {
 *     struct Shard {
 *         std::mutex lock;
 *         std::unordered_map<K, V> map;
 *     };
 *
 *     ShardedStorage<Shard, 16> shards_;
 *
 * public:
 *     void insert(const K& key, V value) {
 *         Shard& shard = shards_.shardFor(key);
 *         std::lock_guard lock(shard.lock);
 *         shard.map[key] = std::move(value);
 *     }
 * };
 * @endcode
 *
 * @par Usage in Higher Layers
 * - L4 (Week 13): ConcurrentMap<K, V, Shards> - sharded hash map
 * - Custom: ShardedThreadPool - per-shard work queues
 *
 * @see ConcurrentMap, RingBuffer
 */
template<typename T, size_t Shards = 16>
class ShardedStorage
{
    static_assert((Shards & (Shards - 1)) == 0, "ShardedStorage shard count must be power of 2");
    static_assert(Shards > 0, "ShardedStorage must have at least 1 shard");

  public:
    using value_type = T;
    using size_type = size_t;
    using reference = T&;
    using const_reference = const T&;

    // ========================================================================
    // Constructors
    // ========================================================================

    /**
     * @brief Default constructor - default-constructs all shards
     */
    constexpr ShardedStorage() noexcept(std::is_nothrow_default_constructible_v<T>) : _shards{} {}

    /**
     * @brief Deleted copy constructor
     */
    ShardedStorage(const ShardedStorage&) = delete;

    /**
     * @brief Deleted copy assignment
     */
    ShardedStorage& operator=(const ShardedStorage&) = delete;

    /**
     * @brief Deleted move constructor
     */
    ShardedStorage(ShardedStorage&&) = delete;

    /**
     * @brief Deleted move assignment
     */
    ShardedStorage& operator=(ShardedStorage&&) = delete;

    /**
     * @brief Destructor
     */
    ~ShardedStorage() = default;

    // ========================================================================
    // Capacity
    // ========================================================================

    /**
     * @brief Get number of shards
     * @return Shards (compile-time constant)
     */
    TRLC_NODISCARD static constexpr size_type numShards() noexcept { return Shards; }

    // ========================================================================
    // Shard Access
    // ========================================================================

    /**
     * @brief Access shard by index
     * @param index Shard index in range [0, Shards)
     * @return Reference to shard
     *
     * @warning No bounds checking in release builds
     */
    TRLC_NODISCARD reference shard(size_type index) noexcept
    {
        TRLC_ASSERT(index < Shards, "Shard index out of bounds");
        return _shards[index].value;
    }

    /**
     * @brief Access shard by index (const)
     * @param index Shard index in range [0, Shards)
     * @return Const reference to shard
     */
    TRLC_NODISCARD const_reference shard(size_type index) const noexcept
    {
        TRLC_ASSERT(index < Shards, "Shard index out of bounds");
        return _shards[index].value;
    }

    /**
     * @brief Access shard by key (uses std::hash)
     * @tparam Key Key type (must be hashable)
     * @param key Key to hash
     * @return Reference to shard for this key
     *
     * @par Shard Selection Algorithm
     * 1. Hash key: `h = std::hash<Key>{}(key)`
     * 2. Select shard: `shard = h & (Shards - 1)`
     *
     * @par Hash Quality
     * - Good hash: uniform distribution across shards
     * - Poor hash: clustering (some shards overloaded)
     * - Use high-quality hash for critical paths
     *
     * @par Example
     * @code
     * ShardedStorage<std::mutex, 16> locks;
     * std::string key = "user:42";
     * auto& lock = locks.shardFor(key);  // Get lock for this key
     * @endcode
     */
    template<typename Key>
    TRLC_NODISCARD reference shardFor(const Key& key) noexcept
    {
        return shard(shardIndex(key));
    }

    /**
     * @brief Access shard by key (const)
     * @tparam Key Key type (must be hashable)
     * @param key Key to hash
     * @return Const reference to shard for this key
     */
    template<typename Key>
    TRLC_NODISCARD const_reference shardFor(const Key& key) const noexcept
    {
        return shard(shardIndex(key));
    }

    // ========================================================================
    // Shard Index Calculation
    // ========================================================================

    /**
     * @brief Calculate shard index for key
     * @tparam Key Key type (must be hashable)
     * @param key Key to hash
     * @return Shard index in range [0, Shards)
     * @par Performance
     * - Hash: O(1) depends on std::hash<Key>
     * - Mask: O(1) bitwise AND (~1 cycle)
     */
    template<typename Key>
    TRLC_NODISCARD static size_type shardIndex(const Key& key) noexcept
    {
        // Use std::hash for key hashing
        size_type hash = std::hash<Key>{}(key);

        // Fast modulo via bitwise AND (requires power-of-2 shards)
        return hash & (Shards - 1);
    }

  private:
    // Cache-aligned shards to prevent false sharing
    CacheAligned<T> _shards[Shards];  // NOLINT
};

}  // namespace trlc::threadsafe::core
