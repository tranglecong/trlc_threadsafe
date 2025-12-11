cmake_minimum_required(VERSION 3.16)

project(trlc-threadsafe
    VERSION 2.0.0
    DESCRIPTION "Modern C++ concurrency library with policy-based design"
    LANGUAGES CXX
)

# C++ standard - Try C++20, fall back to C++17 (required)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED OFF)  # Allow fallback
set(CMAKE_CXX_EXTENSIONS OFF)

# Ensure at least C++17 is available
if(CMAKE_CXX_STANDARD LESS 17)
    message(FATAL_ERROR "C++17 or higher is required")
endif()

# Report which standard is being used
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    if(CMAKE_CXX_STANDARD EQUAL 20)
        message(STATUS "C++ Standard: C++20 (with C++17 fallback)")
    else()
        message(STATUS "C++ Standard: C++17 (required minimum)")
    endif()
endif()

# Options
option(TRLC_BUILD_TESTS "Build tests" ON)
option(TRLC_BUILD_BENCHMARKS "Build benchmarks" ON)
option(TRLC_BUILD_EXAMPLES "Build examples" ON)
option(TRLC_ENABLE_SANITIZERS "Enable sanitizers (TSAN/ASAN/UBSAN)" OFF)
option(TRLC_ENABLE_COVERAGE "Enable coverage reporting" OFF)

# Compiler warnings interface library
add_library(trlc_warnings INTERFACE)
target_compile_options(trlc_warnings INTERFACE
    $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:
        -Wall -Wextra -Werror -Wpedantic
        # Useful warnings
        -Wcast-align
        -Wformat=2
        -Winit-self
        -Woverloaded-virtual
        -Wredundant-decls
        -Wshadow
        # Disabled warnings (too strict or false positives)
        -Wno-ctor-dtor-privacy      # SFINAE helper structs
        -Wno-switch-default          # Exhaustive enums don't need default
        -Wno-old-style-cast          # C library compatibility
    >
    $<$<CXX_COMPILER_ID:MSVC>:
        /W4 /WX
        /permissive-
    >
)

# Export compile commands for IDE integration (clangd, etc.)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Main library (header-only)
add_library(trlc-threadsafe INTERFACE)
add_library(trlc::threadsafe ALIAS trlc-threadsafe)

target_include_directories(trlc-threadsafe INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

target_link_libraries(trlc-threadsafe INTERFACE
    trlc_warnings
)

# Find dependencies
find_package(Threads REQUIRED)
target_link_libraries(trlc-threadsafe INTERFACE Threads::Threads)

# Feature detection (C++17/20, platform, compiler)
include(cmake/FeatureDetection.cmake)
detect_all_features(trlc-threadsafe)

# Sanitizers
if(TRLC_ENABLE_SANITIZERS)
    include(cmake/Sanitizers.cmake)
    enable_sanitizers(trlc-threadsafe)
    setup_sanitizer_suppressions()
    print_sanitizer_summary()
endif()

# Coverage
if(TRLC_ENABLE_COVERAGE)
    include(cmake/Coverage.cmake)
    enable_coverage(trlc-threadsafe)
    add_coverage_targets(EXCLUDE_TESTS)
    print_coverage_status()
endif()

# Tests
if(TRLC_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# Benchmarks
if(TRLC_BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()

# Examples
if(TRLC_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

# Installation
include(GNUInstallDirs)
install(TARGETS trlc-threadsafe trlc_warnings
    EXPORT trlc-threadsafe-targets
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

install(DIRECTORY include/
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    FILES_MATCHING PATTERN "*.hpp"
)

# Package configuration
include(CMakePackageConfigHelpers)
configure_package_config_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/trlc-threadsafe-config.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/trlc-threadsafe-config.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/trlc-threadsafe
)

write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/trlc-threadsafe-config-version.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)

install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/trlc-threadsafe-config.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/trlc-threadsafe-config-version.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/trlc-threadsafe
)

install(EXPORT trlc-threadsafe-targets
    FILE trlc-threadsafe-targets.cmake
    NAMESPACE trlc::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/trlc-threadsafe
)

# Uninstall target
if(NOT TARGET uninstall)
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/cmake_uninstall.cmake.in"
        "${CMAKE_CURRENT_BINARY_DIR}/cmake_uninstall.cmake"
        IMMEDIATE @ONLY
    )
    
    add_custom_target(uninstall
        COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_BINARY_DIR}/cmake_uninstall.cmake
        COMMENT "Uninstalling TRLC-ThreadSafe"
    )
endif()

# Print configuration summary
message(STATUS "")
message(STATUS "═══════════════════════════════════════════════════════════")
message(STATUS "  TRLC-ThreadSafe v${PROJECT_VERSION} Configuration")
message(STATUS "═══════════════════════════════════════════════════════════")
message(STATUS "  C++ Standard:       C++${CMAKE_CXX_STANDARD}")
message(STATUS "  Build Type:         ${CMAKE_BUILD_TYPE}")
message(STATUS "  Compiler:           ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
message(STATUS "")
message(STATUS "  Options:")
message(STATUS "    Build Tests:      ${TRLC_BUILD_TESTS}")
message(STATUS "    Build Benchmarks: ${TRLC_BUILD_BENCHMARKS}")
message(STATUS "    Build Examples:   ${TRLC_BUILD_EXAMPLES}")
message(STATUS "    Sanitizers:       ${TRLC_ENABLE_SANITIZERS}")
message(STATUS "    Coverage:         ${TRLC_ENABLE_COVERAGE}")
message(STATUS "═══════════════════════════════════════════════════════════")
message(STATUS "")
