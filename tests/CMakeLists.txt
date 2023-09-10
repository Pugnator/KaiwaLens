cmake_minimum_required(VERSION 3.21)

project(wakaTest LANGUAGES CXX)

include(FetchContent)
include(GoogleTest)
include(CTest)
enable_testing()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(GTEST ${CMAKE_CURRENT_SOURCE_DIR}/googletest)

set(GOOGLETEST_DIR ${GTEST})

if(EXISTS ${GOOGLETEST_DIR})
    set(GTestSrc ${GOOGLETEST_DIR}/googletest)
    set(GMockSrc ${GOOGLETEST_DIR}/googlemock)
else()
    message(FATAL_ERROR "No googletest src dir found - set GOOGLETEST_DIR to enable!")
endif()

set(GTestFiles ${GTestSrc}/src/gtest-all.cc)
set(GTestIncludes ${GTestSrc} ${GTestSrc}/include)

if(NOT ${GMockSrc} STREQUAL "")
    list(APPEND GTestFiles ${GMockSrc}/src/gmock-all.cc)
    list(APPEND GTestIncludes ${GMockSrc} ${GMockSrc}/include)
endif()

set(TESTCASE_KANA_MANIP
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/kana/tst_translit.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/kana/tst_kana_proc.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/kana/tst_kana_endings.cc
)

add_executable(wakaTest main.cc ${TESTCASE_KANA_MANIP} ${GTestFiles})

target_include_directories(wakaTest PUBLIC ${GTestIncludes})
add_test(NAME wakaTest COMMAND Test)
target_link_libraries(wakaTest PUBLIC wakaDLL)


gtest_discover_tests(wakaTest)