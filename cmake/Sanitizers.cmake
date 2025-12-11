# Sanitizer Configuration
#
# This module enables sanitizers for the target:
# - Thread Sanitizer (TSAN): Detects data races
# - Address Sanitizer (ASAN): Detects memory errors
# - Undefined Behavior Sanitizer (UBSAN): Detects undefined behavior
# - Memory Sanitizer (MSAN): Detects uninitialized memory reads

function(enable_sanitizers target)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        # Thread Sanitizer (default enabled)
        option(TRLC_TSAN "Enable Thread Sanitizer" ON)
        if(TRLC_TSAN)
            message(STATUS "Sanitizer: Thread Sanitizer (TSAN) enabled")
            target_compile_options(${target} INTERFACE
                -fsanitize=thread
                -g
                -O1
                -fno-omit-frame-pointer
            )
            target_link_options(${target} INTERFACE
                -fsanitize=thread
            )
        endif()
        
        # Address Sanitizer (mutually exclusive with TSAN)
        option(TRLC_ASAN "Enable Address Sanitizer" OFF)
        if(TRLC_ASAN)
            if(TRLC_TSAN)
                message(FATAL_ERROR "ASAN and TSAN cannot be enabled simultaneously")
            endif()
            message(STATUS "Sanitizer: Address Sanitizer (ASAN) enabled")
            target_compile_options(${target} INTERFACE
                -fsanitize=address
                -fsanitize-address-use-after-scope
                -fno-omit-frame-pointer
                -g
                -O1
            )
            target_link_options(${target} INTERFACE
                -fsanitize=address
            )
        endif()
        
        # Undefined Behavior Sanitizer (compatible with ASAN/TSAN)
        option(TRLC_UBSAN "Enable Undefined Behavior Sanitizer" ON)
        if(TRLC_UBSAN)
            message(STATUS "Sanitizer: Undefined Behavior Sanitizer (UBSAN) enabled")
            target_compile_options(${target} INTERFACE
                -fsanitize=undefined
                -fno-omit-frame-pointer
                -g
            )
            target_link_options(${target} INTERFACE
                -fsanitize=undefined
            )
        endif()
        
        # Memory Sanitizer (Clang only, mutually exclusive with ASAN/TSAN)
        option(TRLC_MSAN "Enable Memory Sanitizer" OFF)
        if(TRLC_MSAN)
            if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
                message(FATAL_ERROR "MSAN is only supported with Clang")
            endif()
            if(TRLC_TSAN OR TRLC_ASAN)
                message(FATAL_ERROR "MSAN cannot be enabled with ASAN or TSAN")
            endif()
            message(STATUS "Sanitizer: Memory Sanitizer (MSAN) enabled")
            target_compile_options(${target} INTERFACE
                -fsanitize=memory
                -fsanitize-memory-track-origins
                -fno-omit-frame-pointer
                -g
                -O1
            )
            target_link_options(${target} INTERFACE
                -fsanitize=memory
            )
        endif()
        
        # Leak Sanitizer (can be combined with ASAN)
        option(TRLC_LSAN "Enable Leak Sanitizer" OFF)
        if(TRLC_LSAN)
            if(TRLC_TSAN OR TRLC_MSAN)
                message(WARNING "LSAN works best with ASAN or standalone")
            endif()
            message(STATUS "Sanitizer: Leak Sanitizer (LSAN) enabled")
            if(NOT TRLC_ASAN)
                target_compile_options(${target} INTERFACE
                    -fsanitize=leak
                    -fno-omit-frame-pointer
                    -g
                )
                target_link_options(${target} INTERFACE
                    -fsanitize=leak
                )
            endif()
        endif()
        
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "MSVC")
        # MSVC supports ASAN
        option(TRLC_ASAN "Enable Address Sanitizer" OFF)
        if(TRLC_ASAN)
            message(STATUS "Sanitizer: Address Sanitizer (ASAN) enabled (MSVC)")
            target_compile_options(${target} INTERFACE
                /fsanitize=address
            )
        endif()
    else()
        message(STATUS "Sanitizers: Not supported on this compiler")
    endif()
endfunction()

# Function to setup sanitizer suppressions file
function(setup_sanitizer_suppressions)
    set(SUPPRESSIONS_DIR "${CMAKE_SOURCE_DIR}/sanitizers")
    
    # TSAN suppressions
    if(TRLC_TSAN AND EXISTS "${SUPPRESSIONS_DIR}/tsan.supp")
        message(STATUS "Sanitizer: Using TSAN suppressions file")
        set(ENV{TSAN_OPTIONS} "suppressions=${SUPPRESSIONS_DIR}/tsan.supp")
    endif()
    
    # LSAN suppressions
    if(TRLC_LSAN AND EXISTS "${SUPPRESSIONS_DIR}/lsan.supp")
        message(STATUS "Sanitizer: Using LSAN suppressions file")
        set(ENV{LSAN_OPTIONS} "suppressions=${SUPPRESSIONS_DIR}/lsan.supp")
    endif()
    
    # UBSAN suppressions
    if(TRLC_UBSAN AND EXISTS "${SUPPRESSIONS_DIR}/ubsan.supp")
        message(STATUS "Sanitizer: Using UBSAN suppressions file")
        set(ENV{UBSAN_OPTIONS} "suppressions=${SUPPRESSIONS_DIR}/ubsan.supp")
    endif()
endfunction()

# Function to print sanitizer configuration summary
function(print_sanitizer_summary)
    message(STATUS "")
    message(STATUS "Sanitizer Configuration:")
    if(TRLC_TSAN)
        message(STATUS "  Thread Sanitizer (TSAN):      ENABLED")
    endif()
    if(TRLC_ASAN)
        message(STATUS "  Address Sanitizer (ASAN):     ENABLED")
    endif()
    if(TRLC_UBSAN)
        message(STATUS "  UB Sanitizer (UBSAN):         ENABLED")
    endif()
    if(TRLC_MSAN)
        message(STATUS "  Memory Sanitizer (MSAN):      ENABLED")
    endif()
    if(TRLC_LSAN)
        message(STATUS "  Leak Sanitizer (LSAN):        ENABLED")
    endif()
    if(NOT TRLC_TSAN AND NOT TRLC_ASAN AND NOT TRLC_UBSAN AND NOT TRLC_MSAN AND NOT TRLC_LSAN)
        message(STATUS "  No sanitizers enabled")
    endif()
    message(STATUS "")
endfunction()
