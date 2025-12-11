# Coverage Configuration
#
# This module enables code coverage reporting using gcov/lcov (GCC/Clang)
# Provides functions to:
# - Enable coverage instrumentation
# - Generate coverage reports (HTML, XML, text)
# - Integrate with CTest
# - Exclude third-party and test code

include(CMakeParseArguments)

# Check if coverage tools are available
find_program(LCOV_PATH lcov)
find_program(GENHTML_PATH genhtml)
find_program(GCOV_PATH gcov)

if(LCOV_PATH AND GENHTML_PATH AND GCOV_PATH)
    set(COVERAGE_TOOLS_AVAILABLE TRUE)
else()
    set(COVERAGE_TOOLS_AVAILABLE FALSE)
endif()

# Function to enable coverage for a target
function(enable_coverage target)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        message(WARNING "Coverage is only supported with GCC or Clang")
        return()
    endif()
    
    if(NOT CMAKE_BUILD_TYPE MATCHES "Debug")
        message(WARNING "Coverage is recommended with Debug build type")
    endif()
    
    message(STATUS "Coverage: Enabled for target ${target}")
    
    # Add coverage compile flags
    target_compile_options(${target} INTERFACE
        --coverage           # Equivalent to -fprofile-arcs -ftest-coverage
        -O0                  # Disable optimization for accurate line coverage
        -g                   # Include debug symbols
        -fno-inline          # Prevent inlining for accurate function coverage
        -fno-inline-small-functions
        -fno-default-inline
    )
    
    # Add coverage link flags
    target_link_options(${target} INTERFACE
        --coverage
    )
endfunction()

# Function to add coverage targets
function(add_coverage_targets)
    if(NOT COVERAGE_TOOLS_AVAILABLE)
        message(STATUS "Coverage: Tools not found (lcov, genhtml, gcov)")
        message(STATUS "  Install with: sudo apt-get install lcov (Ubuntu/Debian)")
        message(STATUS "            or: brew install lcov (macOS)")
        return()
    endif()
    
    set(COVERAGE_OUTPUT_DIR "${CMAKE_BINARY_DIR}/coverage")
    set(COVERAGE_INFO_FILE "${COVERAGE_OUTPUT_DIR}/coverage.info")
    set(COVERAGE_CLEANED_FILE "${COVERAGE_OUTPUT_DIR}/coverage_cleaned.info")
    set(COVERAGE_HTML_DIR "${COVERAGE_OUTPUT_DIR}/html")
    
    # Parse arguments
    set(options EXCLUDE_TESTS EXCLUDE_EXTERNAL)
    set(oneValueArgs BASE_DIRECTORY)
    set(multiValueArgs EXCLUDE_PATTERNS)
    cmake_parse_arguments(COV "${options}" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})
    
    # Set base directory (default to project root)
    if(NOT COV_BASE_DIRECTORY)
        set(COV_BASE_DIRECTORY "${PROJECT_SOURCE_DIR}")
    endif()
    
    # Build exclude patterns
    set(EXCLUDE_PATTERNS
        # System headers
        "'/usr/*'"
        "'/opt/*'"
        "'/Library/*'"
        "'*/usr/include/*'"
        # Build directory
        "'${CMAKE_BINARY_DIR}/*'"
        # Third-party dependencies
        "'*/_deps/*'"
        "'*/external/*'"
        "'*/third_party/*'"
        # Google Test/Benchmark
        "'*/googletest/*'"
        "'*/googlemock/*'"
        "'*/benchmark/*'"
    )
    
    # Exclude test files if requested
    if(COV_EXCLUDE_TESTS)
        list(APPEND EXCLUDE_PATTERNS
            "'*/tests/*'"
            "'*/test/*'"
            "'*_test.cpp'"
            "'*_test.hpp'"
        )
    endif()
    
    # Add user-provided exclude patterns
    if(COV_EXCLUDE_PATTERNS)
        foreach(pattern ${COV_EXCLUDE_PATTERNS})
            list(APPEND EXCLUDE_PATTERNS "'${pattern}'")
        endforeach()
    endif()
    
    # Create coverage directory
    file(MAKE_DIRECTORY ${COVERAGE_OUTPUT_DIR})
    
    # Target: coverage-clean
    # Clean coverage data
    add_custom_target(coverage-clean
        COMMAND ${CMAKE_COMMAND} -E remove_directory ${COVERAGE_OUTPUT_DIR}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${COVERAGE_OUTPUT_DIR}
        COMMAND ${LCOV_PATH} --directory . --zerocounters
        COMMAND ${CMAKE_COMMAND} -E echo "Coverage data cleaned"
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        COMMENT "Cleaning coverage data"
    )
    
    # Target: coverage-baseline
    # Capture baseline coverage (before running tests)
    add_custom_target(coverage-baseline
        COMMAND ${LCOV_PATH}
            --capture
            --initial
            --directory .
            --output-file ${COVERAGE_INFO_FILE}.base
            --rc lcov_branch_coverage=1
        COMMAND ${CMAKE_COMMAND} -E echo "Baseline coverage captured"
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        DEPENDS coverage-clean
        COMMENT "Capturing baseline coverage"
    )
    
    # Target: coverage-capture
    # Capture coverage after running tests
    add_custom_target(coverage-capture
        COMMAND ${LCOV_PATH}
            --capture
            --directory .
            --output-file ${COVERAGE_INFO_FILE}.test
            --rc lcov_branch_coverage=1
        COMMAND ${LCOV_PATH}
            --add-tracefile ${COVERAGE_INFO_FILE}.base
            --add-tracefile ${COVERAGE_INFO_FILE}.test
            --output-file ${COVERAGE_INFO_FILE}
            --rc lcov_branch_coverage=1
        COMMAND ${CMAKE_COMMAND} -E echo "Test coverage captured"
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        COMMENT "Capturing test coverage"
    )
    
    # Target: coverage-filter
    # Filter out unwanted files from coverage
    add_custom_target(coverage-filter
        COMMAND ${LCOV_PATH}
            --remove ${COVERAGE_INFO_FILE}
            ${EXCLUDE_PATTERNS}
            --output-file ${COVERAGE_CLEANED_FILE}
            --rc lcov_branch_coverage=1
        COMMAND ${CMAKE_COMMAND} -E echo "Coverage data filtered"
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        DEPENDS coverage-capture
        COMMENT "Filtering coverage data"
    )
    
    # Target: coverage-report
    # Generate HTML coverage report
    add_custom_target(coverage-report
        COMMAND ${GENHTML_PATH}
            ${COVERAGE_CLEANED_FILE}
            --output-directory ${COVERAGE_HTML_DIR}
            --title "TRLC-ThreadSafe Coverage Report"
            --legend
            --branch-coverage
            --rc genhtml_branch_coverage=1
            --demangle-cpp
        COMMAND ${CMAKE_COMMAND} -E echo ""
        COMMAND ${CMAKE_COMMAND} -E echo "Coverage report generated:"
        COMMAND ${CMAKE_COMMAND} -E echo "  ${COVERAGE_HTML_DIR}/index.html"
        COMMAND ${CMAKE_COMMAND} -E echo ""
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        DEPENDS coverage-filter
        COMMENT "Generating HTML coverage report"
    )
    
    # Target: coverage-summary
    # Print coverage summary to console
    add_custom_target(coverage-summary
        COMMAND ${LCOV_PATH}
            --summary ${COVERAGE_CLEANED_FILE}
            --rc lcov_branch_coverage=1
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        DEPENDS coverage-filter
        COMMENT "Coverage Summary"
    )
    
    # Target: coverage
    # Main coverage target - runs everything
    add_custom_target(coverage
        DEPENDS coverage-report coverage-summary
        COMMENT "Generating complete coverage report"
    )
    
    # Add instructions
    message(STATUS "Coverage: Targets added")
    message(STATUS "  Usage:")
    message(STATUS "    1. cmake -DTRLC_ENABLE_COVERAGE=ON ..")
    message(STATUS "    2. make")
    message(STATUS "    3. ctest  # Run tests")
    message(STATUS "    4. make coverage  # Generate report")
    message(STATUS "")
    message(STATUS "  Individual targets:")
    message(STATUS "    make coverage-clean     - Clean coverage data")
    message(STATUS "    make coverage-baseline  - Capture baseline")
    message(STATUS "    make coverage-capture   - Capture after tests")
    message(STATUS "    make coverage-filter    - Filter unwanted files")
    message(STATUS "    make coverage-report    - Generate HTML report")
    message(STATUS "    make coverage-summary   - Print summary")
    message(STATUS "    make coverage           - All of the above")
endfunction()

# Function to setup coverage for CTest integration
function(setup_coverage_ctest)
    if(NOT COVERAGE_TOOLS_AVAILABLE)
        return()
    endif()
    
    # Configure CTest to work with coverage
    set(CTEST_COVERAGE_COMMAND ${GCOV_PATH} PARENT_SCOPE)
    
    # Create CTest configuration
    configure_file(
        ${CMAKE_CURRENT_LIST_DIR}/CTestCustom.cmake.in
        ${CMAKE_BINARY_DIR}/CTestCustom.cmake
        @ONLY
    )
endfunction()

# Macro to print coverage status
macro(print_coverage_status)
    message(STATUS "")
    message(STATUS "Coverage Configuration:")
    message(STATUS "  Enabled:      ${TRLC_ENABLE_COVERAGE}")
    message(STATUS "  Tools Found:  ${COVERAGE_TOOLS_AVAILABLE}")
    if(COVERAGE_TOOLS_AVAILABLE)
        message(STATUS "  lcov:         ${LCOV_PATH}")
        message(STATUS "  genhtml:      ${GENHTML_PATH}")
        message(STATUS "  gcov:         ${GCOV_PATH}")
    else()
        message(STATUS "  Note: Install lcov to enable coverage reporting")
    endif()
    message(STATUS "")
endmacro()
