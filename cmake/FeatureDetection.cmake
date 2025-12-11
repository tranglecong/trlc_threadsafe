# Feature Detection for C++17/20 features
#
# This module detects available C++17/20 features and defines macros:
# C++17 Features:
# - TRLC_HAS_CPP17_OPTIONAL: std::optional support
# - TRLC_HAS_CPP17_VARIANT: std::variant support
# - TRLC_HAS_CPP17_IF_CONSTEXPR: if constexpr support
# - TRLC_HAS_CPP17_SHARED_MUTEX: std::shared_mutex support
#
# C++20 Features:
# - TRLC_HAS_CPP20_CONCEPTS: C++20 concepts support
# - TRLC_HAS_CPP20_COROUTINES: C++20 coroutines support
# - TRLC_HAS_CPP20_JTHREAD: std::jthread support
# - TRLC_HAS_CPP20_ATOMIC_WAIT: atomic wait/notify support
#
# Platform Features:
# - TRLC_HAS_PTHREAD: POSIX threads support
# - TRLC_HAS_ATOMIC_OPS: Atomic operations support
#
# Compiler Features:
# - TRLC_HAS_RTTI: Runtime type information
# - TRLC_HAS_EXCEPTIONS: Exception handling

include(CheckCXXSourceCompiles)
include(CheckIncludeFileCXX)

# Function to detect C++17 features
function(detect_cpp17_features target)
    message(STATUS "Detecting C++17 features...")
    
    # Test for std::optional
    check_cxx_source_compiles("
        #include <optional>
        int main() {
            std::optional<int> opt = 42;
            return opt.value();
        }
    " HAS_CPP17_OPTIONAL)
    
    if(HAS_CPP17_OPTIONAL)
        target_compile_definitions(${target} INTERFACE TRLC_HAS_CPP17_OPTIONAL=1)
        message(STATUS "  std::optional: Available")
    else()
        message(STATUS "  std::optional: Not available")
    endif()
    
    # Test for std::variant
    check_cxx_source_compiles("
        #include <variant>
        int main() {
            std::variant<int, double> var = 42;
            return std::get<int>(var);
        }
    " HAS_CPP17_VARIANT)
    
    if(HAS_CPP17_VARIANT)
        target_compile_definitions(${target} INTERFACE TRLC_HAS_CPP17_VARIANT=1)
        message(STATUS "  std::variant: Available")
    else()
        message(STATUS "  std::variant: Not available")
    endif()
    
    # Test for if constexpr
    check_cxx_source_compiles("
        template<typename T>
        int test(T value) {
            if constexpr (sizeof(T) == 4) {
                return 1;
            } else {
                return 2;
            }
        }
        int main() {
            return test(42);
        }
    " HAS_CPP17_IF_CONSTEXPR)
    
    if(HAS_CPP17_IF_CONSTEXPR)
        target_compile_definitions(${target} INTERFACE TRLC_HAS_CPP17_IF_CONSTEXPR=1)
        message(STATUS "  if constexpr: Available")
    else()
        message(STATUS "  if constexpr: Not available")
    endif()
    
    # Test for std::shared_mutex
    check_cxx_source_compiles("
        #include <shared_mutex>
        int main() {
            std::shared_mutex mtx;
            std::shared_lock<std::shared_mutex> lock(mtx);
            return 0;
        }
    " HAS_CPP17_SHARED_MUTEX)
    
    if(HAS_CPP17_SHARED_MUTEX)
        target_compile_definitions(${target} INTERFACE TRLC_HAS_CPP17_SHARED_MUTEX=1)
        message(STATUS "  std::shared_mutex: Available")
    else()
        message(STATUS "  std::shared_mutex: Not available")
    endif()
endfunction()

# Function to detect C++20 features
function(detect_cpp20_features target)
    message(STATUS "Detecting C++20 features...")
    
    # Save current CMAKE_REQUIRED_FLAGS
    set(CMAKE_REQUIRED_FLAGS_SAVE ${CMAKE_REQUIRED_FLAGS})
    set(CMAKE_REQUIRED_FLAGS "${CMAKE_REQUIRED_FLAGS} -std=c++20")
    
    # Test for C++20 concepts
    check_cxx_source_compiles("
        #include <concepts>
        template<typename T>
        concept Integral = std::is_integral_v<T>;
        
        template<Integral T>
        T add(T a, T b) { return a + b; }
        
        int main() {
            return add(1, 2);
        }
    " HAS_CPP20_CONCEPTS)
    
    if(HAS_CPP20_CONCEPTS)
        target_compile_definitions(${target} INTERFACE TRLC_HAS_CPP20_CONCEPTS=1)
        message(STATUS "  C++20 concepts: Available")
    else()
        message(STATUS "  C++20 concepts: Not available (falling back to C++17 enable_if)")
    endif()
    
    # Test for C++20 coroutines
    check_cxx_source_compiles("
        #include <coroutine>
        
        struct Task {
            struct promise_type {
                Task get_return_object() { return {}; }
                std::suspend_never initial_suspend() { return {}; }
                std::suspend_never final_suspend() noexcept { return {}; }
                void return_void() {}
                void unhandled_exception() {}
            };
        };
        
        Task example() {
            co_return;
        }
        
        int main() {
            return 0;
        }
    " HAS_CPP20_COROUTINES)
    
    if(HAS_CPP20_COROUTINES)
        target_compile_definitions(${target} INTERFACE TRLC_HAS_CPP20_COROUTINES=1)
        message(STATUS "  C++20 coroutines: Available")
    else()
        message(STATUS "  C++20 coroutines: Not available")
    endif()
    
    # Test for C++20 std::jthread
    check_cxx_source_compiles("
        #include <thread>
        int main() {
            std::jthread t([]{ });
            return 0;
        }
    " HAS_CPP20_JTHREAD)
    
    if(HAS_CPP20_JTHREAD)
        target_compile_definitions(${target} INTERFACE TRLC_HAS_CPP20_JTHREAD=1)
        message(STATUS "  C++20 std::jthread: Available")
    else()
        message(STATUS "  C++20 std::jthread: Not available")
    endif()
    
    # Test for C++20 std::atomic::wait/notify
    check_cxx_source_compiles("
        #include <atomic>
        int main() {
            std::atomic<int> x{0};
            x.wait(0);
            x.notify_one();
            return 0;
        }
    " HAS_CPP20_ATOMIC_WAIT)
    
    if(HAS_CPP20_ATOMIC_WAIT)
        target_compile_definitions(${target} INTERFACE TRLC_HAS_CPP20_ATOMIC_WAIT=1)
        message(STATUS "  C++20 atomic wait/notify: Available")
    else()
        message(STATUS "  C++20 atomic wait/notify: Not available")
    endif()
    
    # Restore CMAKE_REQUIRED_FLAGS
    set(CMAKE_REQUIRED_FLAGS ${CMAKE_REQUIRED_FLAGS_SAVE})
endfunction()

# Function to detect platform features
function(detect_platform_features target)
    message(STATUS "Detecting platform features...")
    
    # Test for POSIX threads
    check_include_file_cxx(pthread.h HAS_PTHREAD_H)
    if(HAS_PTHREAD_H)
        target_compile_definitions(${target} INTERFACE TRLC_HAS_PTHREAD=1)
        message(STATUS "  POSIX threads: Available")
    else()
        message(STATUS "  POSIX threads: Not available")
    endif()
    
    # Test for atomic operations
    check_cxx_source_compiles("
        #include <atomic>
        int main() {
            std::atomic<int> x{0};
            x.store(1, std::memory_order_relaxed);
            int y = x.load(std::memory_order_relaxed);
            x.fetch_add(1, std::memory_order_relaxed);
            bool success = x.compare_exchange_strong(y, 2, std::memory_order_relaxed);
            return success ? 0 : 1;
        }
    " HAS_ATOMIC_OPS)
    
    if(HAS_ATOMIC_OPS)
        target_compile_definitions(${target} INTERFACE TRLC_HAS_ATOMIC_OPS=1)
        message(STATUS "  Atomic operations: Available")
    else()
        message(STATUS "  Atomic operations: Not available")
    endif()
endfunction()

# Function to detect compiler features
function(detect_compiler_features target)
    message(STATUS "Detecting compiler features...")
    
    # Test for RTTI
    check_cxx_source_compiles("
        #include <typeinfo>
        struct Base { virtual ~Base() {} };
        struct Derived : Base {};
        int main() {
            Derived d;
            Base* b = &d;
            return typeid(*b) == typeid(Derived) ? 0 : 1;
        }
    " HAS_RTTI)
    
    if(HAS_RTTI)
        target_compile_definitions(${target} INTERFACE TRLC_HAS_RTTI=1)
        message(STATUS "  RTTI: Enabled")
    else()
        message(STATUS "  RTTI: Disabled")
    endif()
    
    # Test for exceptions
    check_cxx_source_compiles("
        #include <exception>
        int main() {
            try {
                throw std::exception();
            } catch (const std::exception&) {
                return 0;
            }
            return 1;
        }
    " HAS_EXCEPTIONS)
    
    if(HAS_EXCEPTIONS)
        target_compile_definitions(${target} INTERFACE TRLC_HAS_EXCEPTIONS=1)
        message(STATUS "  Exceptions: Enabled")
    else()
        message(STATUS "  Exceptions: Disabled")
    endif()
endfunction()

# Main function to detect all features
function(detect_all_features target)
    message(STATUS "")
    message(STATUS "═══════════════════════════════════════════════════════════")
    message(STATUS "  Feature Detection for ${target}")
    message(STATUS "═══════════════════════════════════════════════════════════")
    
    # Detect C++17 features (always available with C++17 minimum)
    detect_cpp17_features(${target})
    
    # Detect C++20 features (if compiler supports it)
    detect_cpp20_features(${target})
    
    # Detect platform features
    detect_platform_features(${target})
    
    # Detect compiler features
    detect_compiler_features(${target})
    
    message(STATUS "═══════════════════════════════════════════════════════════")
    message(STATUS "")
endfunction()
