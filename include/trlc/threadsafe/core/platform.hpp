#pragma once

#include <cstddef>
#include <cstdint>

namespace trlc::threadsafe::core
{

// ============================================================================
// Cache Line Size Detection
// ============================================================================

#if defined(__cpp_lib_hardware_interference_size) && __cpp_lib_hardware_interference_size >= 201703L
// C++17 standard detection
constexpr size_t CACHE_LINE_SIZE = std::hardware_destructive_interference_size;
#elif defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
// x86/x86_64: 64 bytes
constexpr size_t CACHE_LINE_SIZE = 64;
#elif defined(__aarch64__) || defined(_M_ARM64)
// ARM64: 128 bytes (Apple Silicon M1/M2, some ARM servers)
// Some ARM processors use 64 bytes, but 128 is safe and common for modern ARM
constexpr size_t CACHE_LINE_SIZE = 128;
#elif defined(__arm__) || defined(_M_ARM)
// ARM 32-bit: typically 64 bytes
constexpr size_t CACHE_LINE_SIZE = 64;
#elif defined(__powerpc64__) || defined(__ppc64__)
// PowerPC: 128 bytes
constexpr size_t CACHE_LINE_SIZE = 128;
#else
// Conservative default for unknown architectures
constexpr size_t CACHE_LINE_SIZE = 64;
#endif

// ============================================================================
// CPU Pause Instructions
// ============================================================================

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
    // x86/x86_64: Use PAUSE instruction
    #if defined(__GNUC__) || defined(__clang__)
        #define TRLC_CPU_PAUSE() __builtin_ia32_pause()
    #elif defined(_MSC_VER)
        #include <intrin.h>
        #define TRLC_CPU_PAUSE() _mm_pause()
    #else
        #define TRLC_CPU_PAUSE() ((void)0)
    #endif

#elif defined(__aarch64__) || defined(_M_ARM64)
    // ARM64: Use YIELD instruction
    #define TRLC_CPU_PAUSE() __asm__ __volatile__("yield" ::: "memory")

#elif defined(__arm__) || defined(_M_ARM)
    // ARM 32-bit: Use YIELD if available
    #if defined(__ARM_ARCH) && __ARM_ARCH >= 7
        #define TRLC_CPU_PAUSE() __asm__ __volatile__("yield" ::: "memory")
    #else
        #define TRLC_CPU_PAUSE() ((void)0)
    #endif

#else
    // Generic: No-op or compiler barrier
    #define TRLC_CPU_PAUSE() ((void)0)
#endif

// ============================================================================
// Double-Word CAS Support Detection
// ============================================================================

#if defined(__x86_64__) || defined(_M_X64)
    // x86_64 has cmpxchg16b for 128-bit CAS
    #if defined(__GNUC__) || defined(__clang__)
        // Check if __int128 is available
        #if defined(__SIZEOF_INT128__)
constexpr bool HAS_DOUBLE_WORD_CAS = true;
            #pragma GCC diagnostic push
            #pragma GCC diagnostic ignored "-Wpedantic"
using DoubleWord = __int128;
            #pragma GCC diagnostic pop
        #else
constexpr bool HAS_DOUBLE_WORD_CAS = false;
        #endif
    #elif defined(_MSC_VER)
// MSVC doesn't have __int128, but has _InterlockedCompareExchange128
constexpr bool HAS_DOUBLE_WORD_CAS = true;
    #else
constexpr bool HAS_DOUBLE_WORD_CAS = false;
    #endif

#elif defined(__aarch64__) || defined(_M_ARM64)
    // ARM64 has CASP (Compare and Swap Pair) for 128-bit CAS
    #if defined(__SIZEOF_INT128__)
constexpr bool HAS_DOUBLE_WORD_CAS = true;
using DoubleWord = __int128;
    #else
constexpr bool HAS_DOUBLE_WORD_CAS = false;
    #endif

#else
// Other architectures: typically no double-word CAS
constexpr bool HAS_DOUBLE_WORD_CAS = false;
#endif

// ============================================================================
// Pointer Bit Packing Support
// ============================================================================

#if defined(__x86_64__) || defined(_M_X64)
// x86_64: Canonical addresses use only lower 48 bits
// Upper 16 bits can be used for tags
constexpr size_t POINTER_BITS = 48;
constexpr size_t TAG_BITS = 16;
constexpr uintptr_t POINTER_MASK = (1ULL << POINTER_BITS) - 1;
constexpr uintptr_t TAG_MASK = ((1ULL << TAG_BITS) - 1) << POINTER_BITS;

#elif defined(__aarch64__) || defined(_M_ARM64)
// ARM64: Top Byte Ignore (TBI) - 8 bits available in some configurations
// Conservative: use 56 bits for pointer, 8 bits for tag
constexpr size_t POINTER_BITS = 56;
constexpr size_t TAG_BITS = 8;
constexpr uintptr_t POINTER_MASK = (1ULL << POINTER_BITS) - 1;
constexpr uintptr_t TAG_MASK = ((1ULL << TAG_BITS) - 1) << POINTER_BITS;

#else
// Generic: Assume full pointer width, no tag space
constexpr size_t POINTER_BITS = sizeof(void*) * 8;
constexpr size_t TAG_BITS = 0;
constexpr uintptr_t POINTER_MASK = ~uintptr_t(0);
constexpr uintptr_t TAG_MASK = 0;
#endif

// ============================================================================
// Memory Barrier Hints
// ============================================================================

// Full memory barrier (prevents all reordering)
#if defined(__GNUC__) || defined(__clang__)
    #define TRLC_MEMORY_BARRIER() __asm__ __volatile__("" ::: "memory")
#elif defined(_MSC_VER)
    #include <intrin.h>
    #define TRLC_MEMORY_BARRIER() _ReadWriteBarrier()
#else
    #define TRLC_MEMORY_BARRIER() ((void)0)
#endif

// ============================================================================
// Platform Information Struct
// ============================================================================

struct PlatformInfo {
    static constexpr size_t cache_line_size = CACHE_LINE_SIZE;
    static constexpr bool has_double_word_cas = HAS_DOUBLE_WORD_CAS;
    static constexpr size_t pointer_bits = POINTER_BITS;
    static constexpr size_t tag_bits = TAG_BITS;

    // Runtime detection could be added here
    static bool hasAvx2() noexcept;
    static bool hasAvx512() noexcept;
    static size_t hardwareConcurrency() noexcept;
};

}  // namespace trlc::threadsafe::core
