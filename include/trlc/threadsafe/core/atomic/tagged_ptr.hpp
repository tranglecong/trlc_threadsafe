#pragma once

#include <trlc/threadsafe/config.hpp>
#include <trlc/threadsafe/core/atomic/atomic_ptr.hpp>
#include <trlc/threadsafe/core/platform.hpp>

#include <atomic>
#include <cstdint>
#include <type_traits>

namespace trlc::threadsafe::core
{

using ::std::atomic;
using ::std::is_integral_v;
using ::std::is_reference_v;
using ::std::is_unsigned_v;
using ::std::memory_order;
using ::std::memory_order_acq_rel;
using ::std::memory_order_acquire;
using ::std::memory_order_relaxed;
using ::std::memory_order_release;
using ::std::memory_order_seq_cst;

/**
 * @brief Pointer with embedded tag for ABA problem prevention
 *
 * TaggedPtr combines a pointer with a version counter (tag) to prevent the
 * ABA problem in lock-free algorithms. Each modification increments the tag,
 * ensuring that even if a pointer is reused at the same address, the CAS
 * operation will fail due to different tags.
 *
 * @tparam T Pointee type
 * @tparam Tag Tag type (default: uint16_t for x86_64, uint8_t for ARM64)
 *
 * @par ABA Problem Example
 * @code
 * // Without tags - ABA problem:
 * Node* A = head.load();               // [1] Load A
 * // ... A is popped and freed
 * // ... A is reallocated at same address
 * head.compareExchange(A, A->next);    // [2] ❌ False success!
 *
 * // With tags - ABA prevented:
 * TaggedPtr<Node> tagged = head.load();        // [1] Load {A, tag=5}
 * // ... A is popped, freed, reallocated
 * // ... head now points to {A, tag=7}
 * head.compareExchange(tagged, new_tagged);    // [2] ✅ Fails (tag differs)
 * @endcode
 *
 * @par Platform-Specific Implementation
 * - **x86_64**: Uses 48-bit pointers + 16-bit tag (64 bits total)
 * - **ARM64**: Uses 56-bit pointers + 8-bit tag (64 bits total)
 * - **With double-word CAS**: Can use 64-bit pointer + 64-bit tag (128 bits)
 *
 * @par Memory Layout
 * @code
 * // x86_64 (64-bit packed):
 * [63..48] Tag (16 bits) | [47..0] Pointer (48 bits)
 *
 * // ARM64 (64-bit packed):
 * [63..56] Tag (8 bits) | [55..0] Pointer (56 bits)
 *
 * // With double-word CAS (128-bit):
 * [127..64] Tag (64 bits) | [63..0] Pointer (64 bits)
 * @endcode
 *
 * @par Thread Safety
 * TaggedPtr itself is not atomic. Use AtomicTaggedPtr for concurrent access.
 *
 * @par Tag Overflow
 * Tag overflow (wrapping to 0) is acceptable - the probability of ABA with
 * tag wraparound is negligible in practice (1 in 2^16 for 16-bit tags).
 */
template<typename T, typename Tag = uint16_t>
class TaggedPtr
{
    static_assert(!is_reference_v<T>, "TaggedPtr<T>: T cannot be a reference");
    static_assert(is_integral_v<Tag> && is_unsigned_v<Tag>,
                  "TaggedPtr: Tag must be unsigned integral type");
    static_assert(sizeof(Tag) * 8 <= TAG_BITS || HAS_DOUBLE_WORD_CAS,
                  "TaggedPtr: Tag too large for available bits");

  public:
    using pointer = T*;
    using tag_type = Tag;

    // ============================================================================
    // Constructors
    // ============================================================================

    /**
     * @brief Default constructor - null pointer, zero tag
     */
    constexpr TaggedPtr() noexcept : _packed(0) {}

    /**
     * @brief Construct from pointer (tag = 0)
     * @param ptr Pointer value
     */
    explicit constexpr TaggedPtr(T* ptr) noexcept : _packed(packPointer(ptr, 0)) {}

    /**
     * @brief Construct from pointer and tag
     * @param ptr Pointer value
     * @param tag Tag value
     */
    constexpr TaggedPtr(T* ptr, Tag tag) noexcept : _packed(packPointer(ptr, tag))
    {
        TRLC_ASSERT(isValidPointer(ptr), "Pointer uses reserved bits for tag");
    }

    // ============================================================================
    // Accessors
    // ============================================================================

    /**
     * @brief Get pointer value
     * @return Pointer (without tag)
     */
    TRLC_NODISCARD constexpr T* ptr() const noexcept
    {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr)
        return reinterpret_cast<T*>(_packed & POINTER_MASK);
    }

    /**
     * @brief Get tag value
     * @return Tag (version counter)
     */
    TRLC_NODISCARD constexpr Tag tag() const noexcept
    {
        return static_cast<Tag>((_packed & TAG_MASK) >> POINTER_BITS);
    }

    /**
     * @brief Dereference pointer
     * @return Reference to pointee
     * @warning Undefined behavior if pointer is null
     */
    TRLC_NODISCARD T& operator*() const noexcept { return *ptr(); }

    /**
     * @brief Access member through pointer
     * @return Pointer value
     */
    TRLC_NODISCARD T* operator->() const noexcept { return ptr(); }

    /**
     * @brief Convert to bool (true if non-null)
     * @return true if pointer is non-null
     */
    TRLC_NODISCARD explicit constexpr operator bool() const noexcept { return ptr() != nullptr; }

    // ============================================================================
    // Modifiers
    // ============================================================================

    /**
     * @brief Set pointer (preserves tag)
     * @param p New pointer value
     */
    void setPtr(T* p) noexcept
    {
        TRLC_ASSERT(isValidPointer(p), "Pointer uses reserved bits for tag");
        _packed = packPointer(p, tag());
    }

    /**
     * @brief Set tag (preserves pointer)
     * @param t New tag value
     */
    void setTag(Tag t) noexcept { _packed = packPointer(ptr(), t); }

    /**
     * @brief Increment tag
     * @return New tag value (wraps on overflow)
     */
    Tag incrementTag() noexcept
    {
        Tag new_tag = tag() + 1;
        setTag(new_tag);
        return new_tag;
    }

    /**
     * @brief Create new TaggedPtr with incremented tag
     * @return New TaggedPtr with same pointer, incremented tag
     */
    TRLC_NODISCARD TaggedPtr withIncrementedTag() const noexcept
    {
        return TaggedPtr(ptr(), tag() + 1);
    }

    /**
     * @brief Create new TaggedPtr with same pointer, new tag
     * @param new_tag New tag value
     * @return New TaggedPtr
     */
    TRLC_NODISCARD TaggedPtr withTag(Tag new_tag) const noexcept
    {
        return TaggedPtr(ptr(), new_tag);
    }

    /**
     * @brief Create new TaggedPtr with new pointer, incremented tag
     * @param new_ptr New pointer value
     * @return New TaggedPtr
     */
    TRLC_NODISCARD TaggedPtr withPtr(T* new_ptr) const noexcept
    {
        return TaggedPtr(new_ptr, tag() + 1);
    }

    // ============================================================================
    // Comparison operators
    // ============================================================================

    /**
     * @brief Equality comparison (compares both pointer and tag)
     * @param other Other TaggedPtr
     * @return true if both pointer and tag are equal
     */
    TRLC_NODISCARD constexpr bool operator==(const TaggedPtr& other) const noexcept
    {
        return _packed == other._packed;
    }

    /**
     * @brief Inequality comparison
     * @param other Other TaggedPtr
     * @return true if pointer or tag differs
     */
    TRLC_NODISCARD constexpr bool operator!=(const TaggedPtr& other) const noexcept
    {
        return _packed != other._packed;
    }

    /**
     * @brief Compare with plain pointer (ignores tag)
     * @param p Pointer to compare
     * @return true if pointers are equal (tag ignored)
     */
    TRLC_NODISCARD constexpr bool operator==(T* p) const noexcept { return ptr() == p; }

    /**
     * @brief Compare with plain pointer (ignores tag)
     * @param p Pointer to compare
     * @return true if pointers differ (tag ignored)
     */
    TRLC_NODISCARD constexpr bool operator!=(T* p) const noexcept { return ptr() != p; }

    // ============================================================================
    // Utility methods
    // ============================================================================

    /**
     * @brief Check if pointer is null
     * @return true if pointer is null
     */
    TRLC_NODISCARD constexpr bool isNull() const noexcept { return ptr() == nullptr; }

    /**
     * @brief Get raw packed value
     * @return Packed representation
     * @warning Platform-specific, use with caution
     */
    TRLC_NODISCARD constexpr uintptr_t packed() const noexcept { return _packed; }

    /**
     * @brief Reconstruct TaggedPtr from packed value
     * @param packed Packed representation
     * @return TaggedPtr with decoded pointer and tag
     * @warning Platform-specific, use with caution
     */
    static constexpr TaggedPtr fromPacked(uintptr_t packed) noexcept
    {
        TaggedPtr result;
        result._packed = packed;
        return result;
    }

  private:
    // Pack pointer and tag into single word
    // NOLINTNEXTLINE(performance-no-int-to-ptr)
    static constexpr uintptr_t packPointer(T* ptr, Tag tag) noexcept
    {
        auto ptr_bits = reinterpret_cast<uintptr_t>(ptr);  // NOLINT
        auto tag_bits = static_cast<uintptr_t>(tag);
        return (ptr_bits & POINTER_MASK) | ((tag_bits << POINTER_BITS) & TAG_MASK);
    }

    // Check if pointer can be safely packed (doesn't use tag bits)
    static constexpr bool isValidPointer(T* ptr) noexcept
    {
        auto ptr_bits = reinterpret_cast<uintptr_t>(ptr);  // NOLINT
        return (ptr_bits & TAG_MASK) == 0;
    }

    uintptr_t _packed;
};

/**
 * @brief Atomic TaggedPtr for lock-free algorithms
 *
 * Provides atomic operations on TaggedPtr for safe concurrent access.
 * Uses compare-exchange operations to prevent ABA problems.
 *
 * @tparam T Pointee type
 * @tparam Tag Tag type
 *
 * @par Example: Lock-Free Stack with ABA Prevention
 * @code
 * template<typename T>
 * class LockFreeStack {
 *     struct Node {
 *         T value;
 *         Node* next;
 *     };
 *
 *     AtomicTaggedPtr<Node> _head;
 *
 * public:
 *     void push(T value) {
 *         Node* new_node = new Node{std::move(value), nullptr};
 *         TaggedPtr<Node> old_head = _head.load(std::memory_order_relaxed);
 *
 *         do {
 *             new_node->next = old_head.ptr();
 *             // Increment tag to prevent ABA
 *             TaggedPtr<Node> new_head(new_node, old_head.tag() + 1);
 *         } while (!_head.compareExchangeWeak(
 *             old_head, new_head,
 *             std::memory_order_release,
 *             std::memory_order_relaxed
 *         ));
 *     }
 * };
 * @endcode
 */
template<typename T, typename Tag = uint16_t>
class AtomicTaggedPtr
{
  public:
    using tagged_ptr_type = TaggedPtr<T, Tag>;

    /**
     * @brief Default constructor - null pointer, zero tag
     */
    AtomicTaggedPtr() noexcept = default;

    /**
     * @brief Construct with initial value
     * @param initial Initial TaggedPtr value
     */
    explicit AtomicTaggedPtr(tagged_ptr_type initial) noexcept : _packed(initial.packed()) {}

    // Atomic types are not copyable or movable
    AtomicTaggedPtr(const AtomicTaggedPtr&) = delete;
    AtomicTaggedPtr& operator=(const AtomicTaggedPtr&) = delete;
    AtomicTaggedPtr(AtomicTaggedPtr&&) = delete;
    AtomicTaggedPtr& operator=(AtomicTaggedPtr&&) = delete;
    ~AtomicTaggedPtr() = default;

    /**
     * @brief Atomically load TaggedPtr
     * @param order Memory ordering
     * @return Current TaggedPtr value
     */
    TRLC_NODISCARD tagged_ptr_type load(memory_order order = memory_order_seq_cst) const noexcept
    {
        return tagged_ptr_type::fromPacked(_packed.load(order));
    }

    /**
     * @brief Atomically store TaggedPtr
     * @param desired New value
     * @param order Memory ordering
     */
    void store(tagged_ptr_type desired, memory_order order = memory_order_seq_cst) noexcept
    {
        _packed.store(desired.packed(), order);
    }

    /**
     * @brief Atomically exchange TaggedPtr
     * @param desired New value
     * @param order Memory ordering
     * @return Previous value
     */
    TRLC_NODISCARD tagged_ptr_type exchange(tagged_ptr_type desired,
                                            memory_order order = memory_order_seq_cst) noexcept
    {
        return tagged_ptr_type::fromPacked(_packed.exchange(desired.packed(), order));
    }

    /**
     * @brief Atomically compare and swap (weak)
     * @param expected Expected value (updated on failure)
     * @param desired Desired value
     * @param success Memory order on success
     * @param failure Memory order on failure
     * @return true if swap succeeded
     */
    TRLC_NODISCARD bool compareExchangeWeak(tagged_ptr_type& expected, tagged_ptr_type desired,
                                            memory_order success = memory_order_seq_cst,
                                            memory_order failure = memory_order_seq_cst) noexcept
    {
        uintptr_t expected_packed = expected.packed();
        const bool result =
            _packed.compare_exchange_weak(expected_packed, desired.packed(), success, failure);
        if (!result) {
            expected = tagged_ptr_type::fromPacked(expected_packed);
        }
        return result;
    }

    /**
     * @brief Atomically compare and swap (strong)
     * @param expected Expected value (updated on failure)
     * @param desired Desired value
     * @param success Memory order on success
     * @param failure Memory order on failure
     * @return true if swap succeeded
     */
    TRLC_NODISCARD bool compareExchangeStrong(tagged_ptr_type& expected, tagged_ptr_type desired,
                                              memory_order success = memory_order_seq_cst,
                                              memory_order failure = memory_order_seq_cst) noexcept
    {
        uintptr_t expected_packed = expected.packed();
        const bool result =
            _packed.compare_exchange_strong(expected_packed, desired.packed(), success, failure);
        if (!result) {
            expected = tagged_ptr_type::fromPacked(expected_packed);
        }
        return result;
    }

  private:
    atomic<uintptr_t> _packed{0};
};

}  // namespace trlc::threadsafe::core
