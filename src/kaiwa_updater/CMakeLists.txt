cmake_minimum_required(VERSION 3.21)

project(KAIWA_UPDATER VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(KAIWA_UPDATER kaiwa_updater.cc kaiwa_updater.rc)

set_target_properties(KAIWA_UPDATER PROPERTIES OUTPUT_NAME "kaiwa_updater")

# The version macros its .rc needs. Every other binary inherits them by
# linking KAIWA_CORE, which carries KaiwaVersion PUBLIC; the updater is
# standalone by design, so it takes the interface target directly rather
# than a copy of the definitions.
target_link_libraries(KAIWA_UPDATER PRIVATE KaiwaVersion)

target_include_directories(KAIWA_UPDATER PRIVATE
    ${CMAKE_SOURCE_DIR}/externals/picosha2
)

target_link_libraries(KAIWA_UPDATER PRIVATE
    libcurl
    archive
    bz2
)

if(WIN32)
    target_compile_definitions(KAIWA_UPDATER PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

if(NOT MSVC)
    target_compile_options(KAIWA_UPDATER PRIVATE
        $<$<CONFIG:Debug>:-ggdb;-Og>
        $<$<NOT:$<CONFIG:Debug>>:-O2>)
    target_link_options(KAIWA_UPDATER PRIVATE -Wl,--build-id)
endif()
