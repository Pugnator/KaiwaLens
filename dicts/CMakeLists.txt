cmake_minimum_required(VERSION 3.10)

project(Dictionaries)

file(GLOB DICTIONARIES ${CMAKE_CURRENT_SOURCE_DIR}/jlpt/*.csv)

add_custom_target(Dictionaries ALL DEPENDS ${DICTIONARIES})

foreach(CurrentDictFile IN LISTS DICTIONARIES)
    get_filename_component(CurrentDictFileBaseName ${CurrentDictFile} NAME_WE)
    add_custom_command(TARGET Dictionaries PRE_BUILD
        COMMENT "Copying dictionary: ${CurrentDictFile}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CurrentDictFile} "${CMAKE_BINARY_DIR}/dicts/jlpt/${CurrentDictFileBaseName}.csv"
    )
endforeach()

