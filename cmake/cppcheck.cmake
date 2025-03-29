find_program(CPPCHECK cppcheck)
if(CPPCHECK)
    message(STATUS "Cppcheck found: ${CPPCHECK}")

    add_custom_target(
        cppcheck
        COMMAND ${CPPCHECK}
            --enable=all             # Enable all checks
            --inconclusive           # Show inconclusive results
            #--quiet                  # Reduce output noise
            --language=c++           # Set language to C++
            --std=c++20              # Set C++ standard
            --suppress=missingIncludeSystem  # Suppress missing system includes warnings
            --suppress=unusedFunction # Suppress unused function warnings
            --suppressions-list=cmake/suppressions.txt # Use the suppressions file            
            ${CMAKE_SOURCE_DIR}       # Analyze the whole source directory
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        COMMENT "Running Cppcheck..."
    )
else()
    message(WARNING "Cppcheck not found! Static analysis will not be available.")
endif()
