# kaiwa_analyser: KaiwaLens's Japanese analyser as a part of its own (spec 034
# US4, contracts/analyser-boundary.md). The lattice, the joining tables'
# arithmetic and the unknown-word candidates, behind Grammar::IUniDicSource;
# the standard library is all it needs. The data side - the UniDic search,
# the corpus tables, the Lua bindings and the character classes read from
# Lua - stays in kaiwa_core, which links this whole.
add_library(kaiwa_analyser STATIC
  ${CMAKE_CURRENT_SOURCE_DIR}/lemmatizer.cc
  ${CMAKE_CURRENT_SOURCE_DIR}/joins_tables.cc
  ${CMAKE_CURRENT_SOURCE_DIR}/../cpp/nihongo/unicode/unicode_convert.cc
  ${CMAKE_CURRENT_SOURCE_DIR}/../cpp/metrics/profiler.cc
)
kaiwa_strict_warnings(kaiwa_analyser)
target_include_directories(kaiwa_analyser PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../include)
# Built as part of kaiwa_core's DLL: its symbols are kaiwa_core's exports.
target_compile_definitions(kaiwa_analyser PUBLIC KAIWA_CORE_BUILD)
if(KAIWA_PROFILING)
  target_compile_definitions(kaiwa_analyser PUBLIC PROFILER_ENABLED)
endif()
set_target_properties(kaiwa_analyser PROPERTIES POSITION_INDEPENDENT_CODE ON)
