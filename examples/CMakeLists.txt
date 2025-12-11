# Examples Configuration
#
# This automatically finds all *.cpp files and creates individual example executables.
# Each example file becomes its own executable for demonstration purposes.

# Helper function to add an example from a source file
function(add_trlc_example example_source)
    # Extract example name from file path (remove .cpp suffix)
    get_filename_component(example_name ${example_source} NAME_WE)
    
    # Prepend "example_" to avoid naming conflicts
    set(target_name "example_${example_name}")
    
    # Create executable
    add_executable(${target_name} ${example_source})
    
    # Link libraries
    target_link_libraries(${target_name}
        PRIVATE
            trlc::threadsafe
    )
    
    # Set output directory for examples
    set_target_properties(${target_name} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/examples
    )
    
    # Add to examples target group
    set_target_properties(${target_name} PROPERTIES FOLDER "examples")
endfunction()

# Find all example files recursively
file(GLOB_RECURSE EXAMPLE_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp
)

# Create example executables
if(EXAMPLE_SOURCES)
    list(LENGTH EXAMPLE_SOURCES example_count)
    message(STATUS "Found ${example_count} example files:")
    foreach(example_source ${EXAMPLE_SOURCES})
        # Get relative path for better messages
        file(RELATIVE_PATH rel_path ${CMAKE_CURRENT_SOURCE_DIR} ${example_source})
        message(STATUS "  - ${rel_path}")
        add_trlc_example(${example_source})
    endforeach()
else()
    message(STATUS "No example files found (looking for *.cpp in examples/)")
endif()
