cmake_minimum_required(VERSION 3.10)

project(libGRAPHEME LANGUAGES C)

if(NOT CMAKE_GENERATOR)
    set(CMAKE_GENERATOR "MinGW Makefiles" CACHE INTERNAL "" FORCE)
endif()

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)
set(BUILD_SHARED_LIBS ON)

set(VERSION_MAJOR 2)
set(VERSION_MINOR 0)
set(VERSION_PATCH 2)
set(UNICODE_VERSION 15.0.0)



if(CMAKE_SYSTEM_NAME STREQUAL "Linux" OR CMAKE_SYSTEM_NAME STREQUAL "DragonFly" OR CMAKE_SYSTEM_NAME STREQUAL "FreeBSD" OR CMAKE_SYSTEM_NAME STREQUAL "MidnightBSD" OR CMAKE_SYSTEM_NAME STREQUAL "NetBSD")    
    set_target_properties(libGRAPHEME PROPERTIES
        VERSION ${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_PATCH}
        SOVERSION ${VERSION_MAJOR}.${VERSION_MINOR}
    )
    target_link_options(libGRAPHEME PRIVATE "-shared -nostdlib")    
elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin")    
    set_target_properties(libGRAPHEME PROPERTIES
        MACOSX_RPATH ON
        OUTPUT_NAME "libgrapheme.${VERSION_MAJOR}.dylib"
        VERSION ${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_PATCH}
        SOVERSION ${VERSION_MAJOR}.${VERSION_MINOR}
    )    
else()
    #message(FATAL_ERROR "Unsupported system: ${CMAKE_SYSTEM_NAME}")
endif()

set(GRAPHEME_SRC
  src/case.c
  src/character.c
  src/sentence.c
  src/utf8.c
  src/util.c
  src/word.c
  gen/case.c
  gen/character.c
  gen/character-test.c
  gen/line.c
  gen/sentence.c
  gen/sentence-test.c
  gen/word.c
  gen/util.c
)

add_library(libGRAPHEME SHARED ${GRAPHEME_SRC})
set_property(TARGET libGRAPHEME PROPERTY POSITION_INDEPENDENT_CODE 1)
set_target_properties(libGRAPHEME PROPERTIES LINKER_LANGUAGE C)

set_target_properties(libGRAPHEME PROPERTIES PREFIX "")
set_target_properties(libGRAPHEME PROPERTIES OUTPUT_NAME "grapheme")