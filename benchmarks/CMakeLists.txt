# Benchmarks Configuration
#
# This automatically finds all *_benchmark.cpp files and creates individual benchmark executables.
# Each benchmark file becomes its own executable for independent execution and profiling.

# Fetch Google Benchmark
include(FetchContent)
FetchContent_Declare(
    benchmark
    GIT_REPOSITORY https://github.com/google/benchmark.git
    GIT_TAG v1.8.3
)

# Disable benchmark testing
set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)

FetchContent_MakeAvailable(benchmark)

# Helper function to add a benchmark from a source file
function(add_trlc_benchmark benchmark_source)
    # Extract benchmark name from file path (remove _benchmark.cpp suffix)
    get_filename_component(benchmark_name ${benchmark_source} NAME_WE)
    
    # Create executable
    add_executable(${benchmark_name} ${benchmark_source})
    
    # Link libraries
    target_link_libraries(${benchmark_name}
        PRIVATE
            trlc::threadsafe
            benchmark::benchmark_main
    )
    
    # Set optimization for benchmarks
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${benchmark_name} PRIVATE
            -O3
            -march=native
        )
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "MSVC")
        target_compile_options(${benchmark_name} PRIVATE
            /O2
        )
    endif()
endfunction()

# Find all benchmark files recursively
file(GLOB_RECURSE BENCHMARK_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/*_benchmark.cpp
)

# Create benchmark executables
if(BENCHMARK_SOURCES)
    message(STATUS "Found ${CMAKE_MATCH_COUNT} benchmark files:")
    foreach(benchmark_source ${BENCHMARK_SOURCES})
        # Get relative path for better messages
        file(RELATIVE_PATH rel_path ${CMAKE_CURRENT_SOURCE_DIR} ${benchmark_source})
        message(STATUS "  - ${rel_path}")
        add_trlc_benchmark(${benchmark_source})
    endforeach()
else()
    message(STATUS "No benchmark files found (looking for *_benchmark.cpp)")
endif()

# Create placeholder benchmark to ensure benchmarks/ builds even when empty
if(NOT BENCHMARK_SOURCES)
    message(STATUS "Creating placeholder benchmark")
    file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/placeholder_benchmark.cpp
        "#include <benchmark/benchmark.h>\n"
        "static void BM_Placeholder(benchmark::State& state) {\n"
        "    for (auto _ : state) {\n"
        "        benchmark::DoNotOptimize(42);\n"
        "    }\n"
        "}\n"
        "BENCHMARK(BM_Placeholder);\n"
    )
    add_trlc_benchmark(${CMAKE_CURRENT_BINARY_DIR}/placeholder_benchmark.cpp)
endif()
