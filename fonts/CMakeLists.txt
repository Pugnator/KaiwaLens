cmake_minimum_required(VERSION 3.10)

project(Fonts)

file(GLOB FONTS ${CMAKE_CURRENT_SOURCE_DIR}/*.ttf)

add_custom_target(Fonts ALL DEPENDS ${FONTS})

foreach(CurrentFontFile IN LISTS FONTS)
    get_filename_component(CurrentFontFileBaseName ${CurrentFontFile} NAME_WE)
    add_custom_command(TARGET Fonts PRE_BUILD
        COMMENT "Copying font: ${CurrentFontFile}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CurrentFontFile} "${CMAKE_BINARY_DIR}/fonts/${CurrentFontFileBaseName}.ttf"
    )
endforeach()

