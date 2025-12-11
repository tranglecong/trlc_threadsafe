#pragma once

// Feature detection macros (set by CMake)
// TRLC_HAS_CPP20_CONCEPTS - C++20 concepts available
// TRLC_HAS_CPP20_COROUTINES - C++20 coroutines available
// TRLC_HAS_CPP20_JTHREAD - C++20 std::jthread available
// TRLC_HAS_CPP20_ATOMIC_WAIT - C++20 atomic wait/notify available

// Platform detection
#if defined(_WIN32) || defined(_WIN64)
    #define TRLC_PLATFORM_WINDOWS 1
#elif defined(__linux__)
    #define TRLC_PLATFORM_LINUX 1
#elif defined(__APPLE__) && defined(__MACH__)
    #define TRLC_PLATFORM_MACOS 1
#else
    #define TRLC_PLATFORM_UNKNOWN 1
#endif

// Compiler detection
#if defined(__clang__)
    #define TRLC_COMPILER_CLANG 1
#elif defined(__GNUC__) || defined(__GNUG__)
    #define TRLC_COMPILER_GCC 1
#elif defined(_MSC_VER)
    #define TRLC_COMPILER_MSVC 1
#else
    #define TRLC_COMPILER_UNKNOWN 1
#endif

// Attributes
#if defined(__has_cpp_attribute)
    #if __has_cpp_attribute(nodiscard)
        #define TRLC_NODISCARD [[nodiscard]]
    #endif
    #if __has_cpp_attribute(maybe_unused)
        #define TRLC_MAYBE_UNUSED [[maybe_unused]]
    #endif
#endif

#ifndef TRLC_NODISCARD
    #define TRLC_NODISCARD
#endif

#ifndef TRLC_MAYBE_UNUSED
    #define TRLC_MAYBE_UNUSED
#endif

// Force inline
#if defined(TRLC_COMPILER_MSVC)
    #define TRLC_FORCE_INLINE __forceinline
#elif defined(TRLC_COMPILER_GCC) || defined(TRLC_COMPILER_CLANG)
    #define TRLC_FORCE_INLINE __attribute__((always_inline)) inline
#else
    #define TRLC_FORCE_INLINE inline
#endif

// Likely/unlikely hints - use __builtin_expect for branch prediction
#if defined(TRLC_COMPILER_GCC) || defined(TRLC_COMPILER_CLANG)
    #define TRLC_LIKELY(x) __builtin_expect(!!(x), 1)
    #define TRLC_UNLIKELY(x) __builtin_expect(!!(x), 0)
#else
    #define TRLC_LIKELY(x) (x)
    #define TRLC_UNLIKELY(x) (x)
#endif

// Thread safety annotations (Clang)
#if defined(__clang__) && defined(__has_attribute)
    #if __has_attribute(capability)
        #define TRLC_CAPABILITY(x) __attribute__((capability(x)))
        #define TRLC_GUARDED_BY(x) __attribute__((guarded_by(x)))
        #define TRLC_REQUIRES(...) __attribute__((requires_capability(__VA_ARGS__)))
        #define TRLC_ACQUIRE(...) __attribute__((acquire_capability(__VA_ARGS__)))
        #define TRLC_RELEASE(...) __attribute__((release_capability(__VA_ARGS__)))
    #endif
#endif

#ifndef TRLC_CAPABILITY
    #define TRLC_CAPABILITY(x)
    #define TRLC_GUARDED_BY(x)
    #define TRLC_REQUIRES(...)
    #define TRLC_ACQUIRE(...)
    #define TRLC_RELEASE(...)
#endif

// Debug assertions
#ifndef NDEBUG
    #include <cassert>
    #define TRLC_ASSERT(condition, message) assert((condition) && (message))
#else
    #define TRLC_ASSERT(condition, message) ((void)0)
#endif

// Configuration options
#ifndef TRLC_DEFAULT_QUEUE_CAPACITY
    #define TRLC_DEFAULT_QUEUE_CAPACITY 1024
#endif

#ifndef TRLC_DEFAULT_THREAD_COUNT
    #define TRLC_DEFAULT_THREAD_COUNT 0  // 0 = hardware concurrency
#endif