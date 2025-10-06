function(separate_release_and_debug TARGET)
    if(NOT CMAKE_OBJCOPY)
        message(STATUS "Skipping debug symbol separation for ${TARGET}: objcopy not available on this toolchain.")
        return()
    endif()
    # NOTE: The dbg extension is used solely because it is used as a standard
    # NOTE: In Linux documentation etc.
    # NOTE: Obtained from https://www.man7.org/linux/man-pages/man1/objcopy.1.html
    add_custom_command(
        TARGET ${TARGET}
        # Separate the Debug Information from the Target file
        COMMAND ${CMAKE_OBJCOPY} ARGS --only-keep-debug $<TARGET_FILE:${TARGET}> $<TARGET_FILE:${TARGET}>.dbg
        # As we have previously separated the debug information from the 
        # previous output, remove all debug information from the same
        COMMAND ${CMAKE_OBJCOPY} ARGS --strip-debug $<TARGET_FILE:${TARGET}>
        # Link the Separate Debug Information with the Final Release
        COMMAND ${CMAKE_OBJCOPY} ARGS --add-gnu-debuglink=$<TARGET_FILE:${TARGET}>.dbg $<TARGET_FILE:${TARGET}>
        POST_BUILD
    )
    # NOTE: Add this to the clean target
    # NOTE: This is needed because otherwise old debug information
    # NOTE:  Will not be cleared upon clean
    set_property(
        TARGET ${TARGET}
        APPEND
            PROPERTY 
                ADDITIONAL_CLEAN_FILES 
                    $<TARGET_FILE:${TARGET}>.dbg

    )
endfunction(separate_release_and_debug)