cmake_minimum_required(VERSION 3.21)

project(KAIWA_CLI LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)


if(NOT MSVC)
  if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(CODE_COVERAGE "-fprofile-arcs -ftest-coverage")
    set(LIBCODE_COVERAGE "-lgcov --coverage")
    set(OPTIM "-ggdb -Og")
    add_definitions(-DKAIWA_DEBUG)
  else()
    set(OPTIM "-O3 -fno-math-errno")
    add_definitions(-DKAIWA_RELEASE)
  endif()
  set(CFLAGS "${CFLAGS} ${OPTIM}")
  set(CXXFLAGS "${CXXFLAGS} ${OPTIM}")
endif()

set(CPPSRC
  kaiwacli.cc
  answers.cc
  lines.cc
  serve.cc
  verbs.cc
  kaiwacli.rc
)

add_executable(KAIWA_CLI ${CPPSRC})
separate_release_and_debug(KAIWA_CLI)
set_target_properties(KAIWA_CLI PROPERTIES OUTPUT_NAME "kaiwa_cli")
target_include_directories(KAIWA_CLI SYSTEM PRIVATE CLI11/include)
kaiwa_strict_warnings(KAIWA_CLI)
kaiwa_windows_manifest(KAIWA_CLI)
# SQLiteCpp: the similar-kanji pack generator (#176) reads the corpus
# directly — it is a batch walk over whole tables, which the DictSearch
# API deliberately does not expose.
target_link_libraries(KAIWA_CLI PUBLIC KAIWA_CORE tinyLog SQLiteCpp)
# The --json answers and serve (spec 038): the JSON library the repository
# already requires for the application; kaiwa_core stays without it.
target_link_libraries(KAIWA_CLI PRIVATE nlohmann_json::nlohmann_json)

target_compile_definitions(KAIWA_CLI PRIVATE
  $<$<CONFIG:Debug>:KAIWA_DEBUG>
  $<$<NOT:$<CONFIG:Debug>>:KAIWA_RELEASE>)

if(MSVC)
  target_compile_options(KAIWA_CLI PRIVATE /bigobj)
else()
  target_compile_options(KAIWA_CLI PRIVATE
    $<$<CONFIG:Debug>:-ggdb;-Og>
    # -O3, IEEE arithmetic: the reasons are in cmake/ocr_shared.cmake.
    $<$<NOT:$<CONFIG:Debug>>:-O3;-fno-math-errno>)
  if(NOT APPLE)
    target_link_options(KAIWA_CLI PRIVATE -Wl,--build-id)
  endif()
endif()