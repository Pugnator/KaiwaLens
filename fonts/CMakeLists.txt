cmake_minimum_required(VERSION 3.10)

project(Fonts)

file(GLOB FONTS ${CMAKE_CURRENT_SOURCE_DIR}/*.ttf)
# The OFL's text travels with the fonts it licenses, and the fallback's
# manifest with the fallback; the installer ships this folder whole.
set(FONT_PAPERS ${CMAKE_CURRENT_SOURCE_DIR}/OFL.txt ${CMAKE_CURRENT_SOURCE_DIR}/KaiwaFallback-SOURCES.txt)

add_custom_target(Fonts ALL DEPENDS ${FONTS})

foreach(CurrentFontFile IN LISTS FONTS)
    get_filename_component(CurrentFontFileBaseName ${CurrentFontFile} NAME_WE)
    add_custom_command(TARGET Fonts PRE_BUILD
        COMMENT "Copying font: ${CurrentFontFile}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CurrentFontFile} "${CMAKE_BINARY_DIR}/fonts/${CurrentFontFileBaseName}.ttf"
    )
endforeach()
foreach(Paper IN LISTS FONT_PAPERS)
    get_filename_component(PaperName ${Paper} NAME)
    add_custom_command(TARGET Fonts PRE_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${Paper} "${CMAKE_BINARY_DIR}/fonts/${PaperName}"
    )
endforeach()

