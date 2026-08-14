cmake_minimum_required(VERSION 3.10)

project(Dictionaries)

file(GLOB DICTIONARIES ${CMAKE_CURRENT_SOURCE_DIR}/jlpt/*.csv)
file(GLOB CURRICULUM_PACKS ${CMAKE_CURRENT_SOURCE_DIR}/curriculum/*.yml)

add_custom_target(Dictionaries ALL DEPENDS ${DICTIONARIES} ${CURRICULUM_PACKS})

foreach(CurrentDictFile IN LISTS DICTIONARIES)
    get_filename_component(CurrentDictFileBaseName ${CurrentDictFile} NAME_WE)
    add_custom_command(TARGET Dictionaries PRE_BUILD
        COMMENT "Copying dictionary: ${CurrentDictFile}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CurrentDictFile} "${CMAKE_BINARY_DIR}/dicts/jlpt/${CurrentDictFileBaseName}.csv"
    )
endforeach()

# Curriculum packs (#353) are INCBIN-embedded from the build dir, same as
# the JLPT CSVs above (kotoba_curriculum.cc).
foreach(CurrentPackFile IN LISTS CURRICULUM_PACKS)
    get_filename_component(CurrentPackFileName ${CurrentPackFile} NAME)
    add_custom_command(TARGET Dictionaries PRE_BUILD
        COMMENT "Copying curriculum pack: ${CurrentPackFile}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CurrentPackFile} "${CMAKE_BINARY_DIR}/dicts/curriculum/${CurrentPackFileName}"
    )
endforeach()

