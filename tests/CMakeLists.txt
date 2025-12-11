# Tests Configuration
#
# This automatically finds all *_test.cpp files and creates individual test executables.
# Each test file becomes its own executable for better isolation and parallel execution.

# Fetch Google Test
include(FetchContent)
FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.14.0
)

# For Windows: Prevent overriding the parent project's compiler/linker settings
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)

FetchContent_MakeAvailable(googletest)

# Include GoogleTest module for test discovery
include(GoogleTest)

# Helper function to add a test from a source file
function(add_trlc_test test_source)
    # Extract test name from file path (remove _test.cpp suffix)
    get_filename_component(test_name ${test_source} NAME_WE)
    
    # Create executable
    add_executable(${test_name} ${test_source})
    
    # Link libraries
    target_link_libraries(${test_name}
        PRIVATE
            trlc::threadsafe
            GTest::gtest_main
            GTest::gmock
    )
    
    # Discover tests for CTest
    gtest_discover_tests(${test_name}
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        PROPERTIES
            LABELS "unit"
    )
endfunction()

# Find all test files recursively
file(GLOB_RECURSE TEST_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/*_test.cpp
)

# Create test executables
if(TEST_SOURCES)
    message(STATUS "Found ${CMAKE_MATCH_COUNT} test files:")
    foreach(test_source ${TEST_SOURCES})
        # Get relative path for better messages
        file(RELATIVE_PATH rel_path ${CMAKE_CURRENT_SOURCE_DIR} ${test_source})
        message(STATUS "  - ${rel_path}")
        add_trlc_test(${test_source})
    endforeach()
else()
    message(STATUS "No test files found (looking for *_test.cpp)")
endif()

# Create placeholder test to ensure tests/ builds even when empty
if(NOT TEST_SOURCES)
    message(STATUS "Creating placeholder test")
    file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/placeholder_test.cpp
        "#include <gtest/gtest.h>\n"
        "TEST(Placeholder, AlwaysPass) { EXPECT_TRUE(true); }\n"
    )
    add_trlc_test(${CMAKE_CURRENT_BINARY_DIR}/placeholder_test.cpp)
endif()
