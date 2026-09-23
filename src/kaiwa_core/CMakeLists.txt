cmake_minimum_required(VERSION 3.21)

if(NOT DEFINED KAIWA_VERSION)
  file(STRINGS "VERSION.txt" KAIWA_VERSION)
  string(STRIP "${KAIWA_VERSION}" KAIWA_VERSION)
endif()
message(STATUS "VERSION: ${KAIWA_VERSION}")

project(KAIWA_CORE VERSION ${KAIWA_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)
# Explicit exports only (#300).
#
# This was ON alongside the KAIWA_API markings — two mechanisms for the same
# job, which is how the ABI stopped being reviewable: nothing distinguished a
# symbol we meant to publish from one that leaked. With it OFF the marking is
# the whole answer, and the resulting table is 629 symbols covering exactly
# the public types (DictSearch and its sub-searches, KanaProc, SettingsManager,
# the grammar stack, DictManagement, Notes, KotobaBattle, JlptTraining) with no
# internals in it.
#
# Turning it off needed no other change: the markings were already sufficient,
# which was not a given — the issue expected fallout.
set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS OFF)
set(BUILD_SHARED_LIBS ON)

option(BUILD_TESTS "Enable building tests" OFF)

if(MSVC)
  add_compile_definitions($<$<CONFIG:Debug>:KAIWA_DEBUG> $<$<NOT:$<CONFIG:Debug>>:KAIWA_RELEASE>)
else()
  if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    add_definitions(-DKAIWA_DEBUG)
    set(CMAKE_CXX_FLAGS_DEBUG  "-ggdb -Og")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -g -Og -fPIC -fprofile-arcs -ftest-coverage")
    set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -lgcov --coverage -Wl,--build-id")

    message("**********************************************************")
    message("Debug optimisation is on. Pausing for 5 seconds...")
    message("**********************************************************")
    execute_process(COMMAND ${CMAKE_COMMAND} -E sleep 5)
  else()
    add_definitions(-DKAIWA_RELEASE)
    # -Ofast used to be appended here and did nothing. CMAKE_CXX_FLAGS comes
    # BEFORE CMAKE_CXX_FLAGS_RELEASE on the command line, so the real line
    # read "-Ofast ... -O3 -DNDEBUG" and the later -O3 reset the optimisation
    # level AND the fast-math options -Ofast implies. Verified rather than
    # assumed: `g++ -Ofast -O3` leaves __FAST_MATH__ undefined, while
    # `g++ -O3 -Ofast` and `-Ofast` alone both define it.
    #
    # Removed because it was one flag reorder away from silently switching
    # the engine's floating point to non-IEEE semantics, while
    # docs/perf/baseline-2026-09-06.md records the build as plain -O3. The
    # optimisation level is unchanged: -O3 was always what applied.
    set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -Wl,--build-id")
    message("**********************************************************")
    message("Release optimisation is on. Pausing for 5 seconds...")
    message("**********************************************************")
    execute_process(COMMAND ${CMAKE_COMMAND} -E sleep 5)
  endif()
endif()

add_definitions(-DKAIWA_VERSION="${KAIWA_VERSION}")

if(NOT MSVC)
  set(CFLAGS "${CFLAGS} ${OPTIM}")
  set(CXXFLAGS "${CXXFLAGS} ${OPTIM}")
endif()

set(SRCDIR cpp)

# Luabind Block
set(LUABIND_SRCS
  ${SRCDIR}/luabind/lua_script_executor.cc
  ${SRCDIR}/luabind/lua_pushers.cc
  ${SRCDIR}/luabind/kaiwa_module.cc
  ${SRCDIR}/luabind/bytecode_loader.cc
  ${SRCDIR}/luabind/lua_context.cc
  ${SRCDIR}/luabind/lua_facade.cc
  ${SRCDIR}/luabind/dict_mgmt_wrapper.cc
  ${SRCDIR}/luabind/dict_search_jmdict_wrapper.cc
  ${SRCDIR}/luabind/dict_search_synonyms_wrapper.cc
  ${SRCDIR}/luabind/dict_search_kanjidict_wrapper.cc
  ${SRCDIR}/luabind/dict_search_jlpt_wrapper.cc
  ${SRCDIR}/luabind/dict_search_tatoeba_wrapper.cc
  ${SRCDIR}/luabind/dict_search_kanjivg_wrapper.cc
  ${SRCDIR}/luabind/dict_search_unidict_wrapper.cc
  ${SRCDIR}/luabind/tokenizer_wrapper.cc
  ${SRCDIR}/luabind/morph_wrapper.cc
  ${SRCDIR}/luabind/resources_map.cc
  ${SRCDIR}/luabind/kana_proc_wrapper.cc
  ${SRCDIR}/luabind/user_notes_wrapper.cc
  ${SRCDIR}/luabind/notes_wrapper.cc
  ${SRCDIR}/luabind/speech_wrapper.cc
  ${SRCDIR}/luabind/settings_wrapper.cc
  ${SRCDIR}/luabind/unicode_wrapper.cc
  ${SRCDIR}/luabind/grammar_wrapper.cc
  ${SRCDIR}/luabind/script_utils_wrapper.cc
)

# Corpus Block
set(CORPUS_SRCS
  ${SRCDIR}/corpus/user_notes.cc
  ${SRCDIR}/corpus/lookup_log.cc
  ${SRCDIR}/corpus/game_corpus.cc
  ${SRCDIR}/corpus/base64.cc
  ${SRCDIR}/corpus/errors.cc
  ${SRCDIR}/corpus/utils.cc
  ${SRCDIR}/corpus/dict_mgmt.cc
  ${SRCDIR}/corpus/unpacker.cc
  ${SRCDIR}/corpus/sql_names.cc
  ${SRCDIR}/corpus/base_dict_compiler.cc
  ${SRCDIR}/corpus/tatoeba/tatoeba_dict_compiler.cc
  ${SRCDIR}/corpus/tatoeba/sentences.cc
  ${SRCDIR}/corpus/tatoeba/links.cc
  ${SRCDIR}/corpus/tatoeba/transcriptions.cc
  ${SRCDIR}/corpus/tatoeba/indices.cc
  ${SRCDIR}/corpus/tatoeba/compiler.cc
  ${SRCDIR}/corpus/tatoeba/tatoeba_audio_compiler.cc
  ${SRCDIR}/corpus/jm_dict_compiler.cc
  ${SRCDIR}/corpus/jm_dict_compiler_v2.cc
  ${SRCDIR}/corpus/kanji_dict_compiler.cc
  ${SRCDIR}/corpus/wordnet_syn_dict_compiler.cc
  ${SRCDIR}/corpus/kanji_vg/kanji_vg_dict_compiler_dom.cc
  ${SRCDIR}/corpus/kanji_vg/kanji_vg_dict_compiler_v2.cc
  ${SRCDIR}/corpus/kanji_vg/stroke_groups.cc
  ${SRCDIR}/corpus/kanji_vg/update_graphics.cc
  ${SRCDIR}/corpus/jlpt_dict_compiler.cc
  ${SRCDIR}/corpus/uni_dict_compiler.cc
  ${SRCDIR}/corpus/corpus_base.cc
  ${SRCDIR}/corpus/xml_content.cc
  ${SRCDIR}/corpus/xml_helper.cc
)

# Nihongo Block
set(NIHONGO_SRCS
  ${SRCDIR}/nihongo/furigana.cc
  ${SRCDIR}/nihongo/pitch_accent.cc
  ${SRCDIR}/nihongo/kanji_strokes.cc
  ${SRCDIR}/nihongo/kanji_similarity.cc
  ${SRCDIR}/nihongo/search/dict_search.cc
  ${SRCDIR}/nihongo/search/dict_search_jlpt.cc
  ${SRCDIR}/nihongo/search/dict_search_jmdict.cc
  ${SRCDIR}/nihongo/search/dict_search_kanjidict.cc
  ${SRCDIR}/nihongo/search/dict_search_tatoeba.cc
  ${SRCDIR}/nihongo/search/dict_search_kanjivg.cc
  ${SRCDIR}/nihongo/search/dict_search_synonyms.cc
  ${SRCDIR}/nihongo/search/dict_search_unidict.cc
  ${SRCDIR}/nihongo/search/impl/jlpt_search.cc
  ${SRCDIR}/nihongo/search/impl/synonyms_search.cc
  ${SRCDIR}/nihongo/search/impl/jmdict_search.cc
  ${SRCDIR}/nihongo/search/impl/kanjidict_search.cc
  ${SRCDIR}/nihongo/search/impl/graphics_search.cc
  ${SRCDIR}/nihongo/search/impl/tatoeba_search.cc
  ${SRCDIR}/nihongo/search/impl/unidic_search.cc
  ${SRCDIR}/nihongo/unicode/unicode_convert.cc
  ${SRCDIR}/nihongo/kana/kana_proc.cc
  ${SRCDIR}/nihongo/kana/kana.cc
  ${SRCDIR}/nihongo/kana/string_generator.cc
  ${SRCDIR}/nihongo/kana/romaji.cc
  ${SRCDIR}/nihongo/kana/kiriji.cc
  ${SRCDIR}/nihongo/kana/gojuuon_kiriji.cc
  ${SRCDIR}/nihongo/kana/gojuuon_romaji.cc
  ${SRCDIR}/nihongo/kana/chouon.cc
  ${SRCDIR}/nihongo/kana/chouon_irregular.cc
  ${SRCDIR}/nihongo/kana/sokuon.cc
  ${SRCDIR}/nihongo/kana/tokushuon.cc
  ${SRCDIR}/nihongo/kana/youon_kiriji.cc
  ${SRCDIR}/nihongo/kana/youon_romaji.cc
  ${SRCDIR}/nihongo/kana/hatsuon.cc
  ${SRCDIR}/nihongo/kana/kurikaeshi.cc
  ${SRCDIR}/nihongo/grammar/inflector_base.cc
  ${SRCDIR}/nihongo/grammar/stemmer_base.cc
  ${SRCDIR}/nihongo/grammar/word_analyzer.cc
  ${SRCDIR}/nihongo/grammar/lemmatizer.cc
  ${SRCDIR}/nihongo/grammar/constructions.cc
)

set(TRAINING_SRCS
)

# AnkiConnect Block
set(ANKI_SRCS
  ${SRCDIR}/nihongo/anki/ac_json.cc
  ${SRCDIR}/nihongo/anki/ac_http.cc
  ${SRCDIR}/nihongo/anki/ac_protocol.cc
  ${SRCDIR}/nihongo/anki/ac_store.cc
  ${SRCDIR}/nihongo/anki/ac_worker.cc
  ${SRCDIR}/nihongo/anki/ac_exporter.cc
  ${SRCDIR}/nihongo/anki/ac_importer.cc
  ${SRCDIR}/nihongo/anki/ac_session.cc
  ${SRCDIR}/nihongo/anki/ac_context.cc
  ${SRCDIR}/nihongo/anki/ankiconnect_api.cc
)

# Kotoba Battle Block
set(KOTOBA_SRCS
  ${SRCDIR}/nihongo/kotoba_battle.cc
  ${SRCDIR}/nihongo/kotoba_feedback.cc
  ${SRCDIR}/nihongo/kotoba_store.cc
  ${SRCDIR}/nihongo/kotoba_crossword.cc
  ${SRCDIR}/nihongo/kotoba_kanji_duel.cc
  ${SRCDIR}/nihongo/kotoba_kanji_forge.cc
  ${SRCDIR}/nihongo/kotoba_sentence.cc
  ${SRCDIR}/nihongo/kotoba_curriculum.cc
  ${SRCDIR}/nihongo/kotoba_pattern_hunt.cc
  ${SRCDIR}/nihongo/kotoba_gairaigo.cc
  ${SRCDIR}/nihongo/review_scheduler.cc
  ${SRCDIR}/nihongo/kotoba_homophone_duel.cc
  ${SRCDIR}/nihongo/kotoba_antonym.cc
  ${SRCDIR}/nihongo/sense_tags.cc
  ${SRCDIR}/nihongo/word_similarity.cc
  ${SRCDIR}/nihongo/voice_setup.cc
  ${SRCDIR}/metrics/profiler.cc
  ${SRCDIR}/nihongo/kotoba_cloze.cc
  ${SRCDIR}/nihongo/kotoba_jukugo.cc
  # The card-game prototype lab (GAME_RESEARCH/). Headless experiments, not
  # modes; they exist to answer FINALISTS.md's questions before any of them
  # costs an ImGui screen.
  ${SRCDIR}/nihongo/proto_lab.cc
  ${SRCDIR}/nihongo/proto_scopa.cc
  ${SRCDIR}/nihongo/proto_gofish.cc
  ${SRCDIR}/nihongo/proto_trick.cc
  ${SRCDIR}/nihongo/proto_claim.cc
  ${SRCDIR}/nihongo/proto_blind.cc
  # The daily run of new words: the acquisition step none of the modes
  # has. Headless; driven by kaiwa_cli learn.
  ${SRCDIR}/nihongo/learn_run.cc
  ${SRCDIR}/nihongo/kotoba_solitaire.cc
  ${SRCDIR}/nihongo/kotoba_chain_puzzle.cc
  ${SRCDIR}/nihongo/kotoba_match_log.cc
  ${SRCDIR}/nihongo/kotoba_bridge.cc
  ${SRCDIR}/kaiwa_runtime.cc
)

# Tokenizer Block
set(TOKENIZER_SRCS
  ${SRCDIR}/nihongo/tokenizer.cc
  ${SRCDIR}/nihongo/tokenizer_dicts.cc
  ${SRCDIR}/nihongo/tokenizer_factory.cc
)
if(KAIWA_WITH_MECAB)
  list(APPEND TOKENIZER_SRCS ${SRCDIR}/nihongo/mecab_tokenizer.cc)
endif()

# Update Block
set(UPDATE_SRCS
  ${SRCDIR}/update/update_checker.cc
  ${SRCDIR}/update/model_updater.cc
  ${SRCDIR}/update/scratch.cc
)

# Settings Block
set(SETTINGS_SRCS
  ${SRCDIR}/settings/manager.cc
)

# Misc Block
set(MISC_SRCS
  ${SRCDIR}/kaiwa_core.rc
)

# Combine all the source blocks
set(CPPSRC
  ${SRCDIR}/events/event.cc
  ${LUABIND_SRCS}
  ${CORPUS_SRCS}
  ${NIHONGO_SRCS}
  ${TRAINING_SRCS}
  ${ANKI_SRCS}
  ${KOTOBA_SRCS}
  ${TOKENIZER_SRCS}
  ${UPDATE_SRCS}
  ${SETTINGS_SRCS}
  ${MISC_SRCS}
)


if(WIN32)
  list (APPEND CPPSRC ${SRCDIR}/dllmain.cc)
else()
  list (APPEND CPPSRC ${SRCDIR}/linux_lib_main.cc)
endif()

add_library(KAIWA_CORE SHARED ${CPPSRC})

# MSVC has no inline assembler, so incbin.h can only declare the embedded
# assets there; these four sources are the ones that ask for them (#381).
# A no-op on GCC/Clang, which keep the .incbin path.
kaiwa_add_embedded_assets(KAIWA_CORE
  ${CMAKE_CURRENT_SOURCE_DIR}/${SRCDIR}/settings/manager.cc
  ${CMAKE_CURRENT_SOURCE_DIR}/${SRCDIR}/corpus/jlpt_dict_compiler.cc
  ${CMAKE_CURRENT_SOURCE_DIR}/${SRCDIR}/nihongo/kotoba_curriculum.cc
  ${CMAKE_CURRENT_SOURCE_DIR}/${SRCDIR}/luabind/resources_map.cc)
# KAIWA_API reads as dllexport only while building this target; every
# consumer of the headers gets dllimport (#300). PRIVATE on purpose — the
# define must not propagate to targets that link the DLL.
target_compile_definitions(KAIWA_CORE PRIVATE KAIWA_CORE_BUILD)
if(KAIWA_PROFILING)
  # PUBLIC: the shells' own RECORD_CALL() sites must see the same setting,
  # or half the call graph would be missing from the report (#380).
  target_compile_definitions(KAIWA_CORE PUBLIC PROFILER_ENABLED)
  message(STATUS "Profiling: RECORD_CALL enabled")
endif()
if(KAIWA_WITH_MECAB)
  target_compile_definitions(KAIWA_CORE PRIVATE KAIWA_HAS_MECAB)
  # PRIVATE: the engine is an implementation detail; MeCabTokenizer is the
  # exported surface and consumers reach it through kaiwa_core.dll.
  target_link_libraries(KAIWA_CORE PRIVATE mecab_engine)
endif()
if(MSVC)
  target_compile_options(KAIWA_CORE PRIVATE /bigobj)
endif()
separate_release_and_debug(KAIWA_CORE)
set_property(TARGET KAIWA_CORE PROPERTY POSITION_INDEPENDENT_CODE 1)
# ELF surface control (#366): without this every symbol is exported on
# Linux and KAIWA_API restricts nothing there. No effect on the PE build,
# which already exports only annotated symbols (verified: no lua* in the
# export table). Untested on Linux from this box (manual-only CI); missing
# KAIWA_API annotations will surface as link errors there, which is the
# point of the exercise.
set_target_properties(KAIWA_CORE PROPERTIES
  CXX_VISIBILITY_PRESET hidden
  C_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN ON)
set_target_properties(KAIWA_CORE PROPERTIES LINKER_LANGUAGE C)

set_target_properties(KAIWA_CORE PROPERTIES PREFIX "")
set_target_properties(KAIWA_CORE PROPERTIES OUTPUT_NAME "kaiwa_core")

include_directories(include include/dicts include/nihongo/anki include/update ${SRCDIR}
    ${CMAKE_SOURCE_DIR}/externals/picosha2)

add_subdirectory(lua)

set(CPP_SOURCE_WITH_EMBEDDED_LUA "${SRCDIR}/luabind/resources_map.cc")
set_source_files_properties(
  ${CPP_SOURCE_WITH_EMBEDDED_LUA}
  PROPERTIES
  OBJECT_DEPENDS LuaBytecode
)

set(SOURCE_LIST_WITH_EMBEDDED_LUA "${CMAKE_CURRENT_SOURCE_DIR}/lua/lua_sources.lst")
set_source_files_properties(
  ${SOURCE_LIST_WITH_EMBEDDED_LUA}
  PROPERTIES
  OBJECT_DEPENDS LuaBytecode
)

# manager.cc embeds basic_settings.yml with INCTXT, so the compiled object
# depends on the file's *contents* — but nothing told CMake that. Editing the
# defaults therefore did not recompile it, and an incremental build kept
# serving the old settings: a change to enable UniDic by default (#318) built
# clean and had no effect at runtime, which is the worst kind of no-op.
#
# add_dependencies(KAIWA_CORE BasicSettings) below only orders the copy step;
# it does not make the object stale. This does.
set_source_files_properties(
  "${SRCDIR}/settings/manager.cc"
  PROPERTIES
  OBJECT_DEPENDS "${BasicSettingsFile}"
)

add_dependencies(KAIWA_CORE LuaCompiler)
add_dependencies(KAIWA_CORE liblua)
add_dependencies(KAIWA_CORE BasicSettings)
add_dependencies(KAIWA_CORE Dictionaries)
add_dependencies(KAIWA_CORE LuaBytecode)

add_dependencies(KAIWA_CORE LibXml2 SQLiteCpp sqlite3 libcurl)

# nlohmann-json was never found by CMake; the GCC build only compiles because
# MSYS2's include directory is on the compiler's default search path, so
# <nlohmann/json.hpp> resolves without anyone asking for it. MSVC has no such
# default and said so. Both toolchains ship a CMake config - MSYS2 in
# share/cmake/nlohmann_json, vcpkg in share/nlohmann_json - so finding it is
# the portable fix rather than an MSVC special case.
#
# Worth knowing what this dependency is for: the core's ONLY consumer is
# src/kaiwa_core/cpp/events/event.cc, which is three lines of #include and
# defines nothing at all - the vestige of the event system spec 009 never
# built (include/events/events.hpp is an empty namespace). Deleting the stub
# would remove the dependency outright; that is a decision about spec 009, not
# about this build.
find_package(nlohmann_json CONFIG REQUIRED)

# libarchive and bzip2 were linked by bare name - `archive`, `bz2` - which
# works only because the GCC build inherits MSYS2's library directory from the
# compiler. MSVC has no such default and says so at the very last step:
#   LINK : fatal error LNK1181: cannot open input file 'archive.lib'
# Both are CMake-provided find modules, so asking for them properly works on
# either toolchain and stops the link depending on where the compiler happens
# to look. (externals/libarchive and externals/bzip2 do not exist despite
# being on the include path - nothing was ever vendored.)
find_package(LibArchive REQUIRED)
find_package(BZip2 REQUIRED)

target_link_libraries(KAIWA_CORE PUBLIC KaiwaVersion)
target_link_libraries(KAIWA_CORE PRIVATE nlohmann_json::nlohmann_json)

target_link_libraries(KAIWA_CORE PRIVATE
    liblua
    LibXml2
    SQLiteCpp
    sqlite3
    libcurl
    yaml-cpp
  tinyLog
    LibArchive::LibArchive
    BZip2::BZip2
  $<$<AND:$<CONFIG:Debug>,$<CXX_COMPILER_ID:GNU>>:gcov>
)

if(WIN32 AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  get_filename_component(COMPILER_DIR "${CMAKE_CXX_COMPILER}" DIRECTORY)
  set(STD_CPP_DLL_PATH "${COMPILER_DIR}/libstdc++-6.dll")
  add_custom_command(TARGET KAIWA_CORE POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${STD_CPP_DLL_PATH}"
          $<TARGET_FILE_DIR:KAIWA_CORE>)
endif()