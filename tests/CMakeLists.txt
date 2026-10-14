cmake_minimum_required(VERSION 3.21)

project(KaiwaCPP_tests LANGUAGES CXX)

include(GoogleTest)
include(CTest)
enable_testing()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(GTEST ${CMAKE_CURRENT_SOURCE_DIR}/googletest)

set(GOOGLETEST_DIR ${GTEST})

if(EXISTS ${GOOGLETEST_DIR})
    set(GTestSrc ${GOOGLETEST_DIR}/googletest)
    set(GMockSrc ${GOOGLETEST_DIR}/googlemock)
else()
    message(FATAL_ERROR "No googletest src dir found - set GOOGLETEST_DIR to enable!")
endif()

# googletest comes from the shared kaiwa_gtest library (built once by
# cmake/googletest_shared.cmake) rather than being compiled again here.
if(NOT TARGET kaiwa_gtest)
  include(${CMAKE_SOURCE_DIR}/cmake/googletest_shared.cmake)
endif()
set(GTestFiles)
set(GTestIncludes ${GTestSrc} ${GTestSrc}/include)

if(NOT ${GMockSrc} STREQUAL "")
    # (gmock is inside kaiwa_gtest too)
    list(APPEND GTestIncludes ${GMockSrc} ${GMockSrc}/include)
endif()

set(TESTCASE_KANA_MANIP
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/kana/tst_translit.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/kana/tst_kana_proc.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/kana/tst_kana_endings.cc
)

set(TESTCASE_USER_NOTES
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/notes/tst_usernotes.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/notes/tst_known_words.cc
)

set(TESTCASE_DICT_SEARCH
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/search/tst_basic_search.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/search/tst_search_performance.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/search/tst_corpus_indexes.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/search/tst_search_followups.cc
)

set(TESTCASE_DICT_UPDATE
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/update/tst_corpus_import.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/update/tst_update.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/update/tst_download_file.cc
    # Opt-in network test (#383): proves the TLS backend can reach a
    # TLS 1.3-only host, and that trust comes from the OS store rather
    # than a bundle that only exists on a build machine.
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/update/tst_tls_reach.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/update/tst_tls_source.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/update/tst_update_summary.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/update/tst_progress_tokens.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/update/tst_model_updater.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/update/tst_asr_model.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/update/tst_transfer_timeouts.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/update/tst_version_compare.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/update/tst_update_rules.cc
    # "Is it installed?" must not answer "no" to a question it could not
    # ask — the repeated download in #383. Needs no corpus: it writes both
    # an empty database and an unreadable one itself.
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/update/tst_dict_presence.cc
    # The published corpus refuses to be published incomplete. Writes every
    # database it checks, so it needs no corpus of its own.
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/update/tst_reader_corpus.cc
    # The engine's tables ride in the corpus, answer what the SQL did, and a
    # corpus without its own is refused (spec 038). Writes its own corpora;
    # one case reads the real one and skips without JMdict.
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/corpus/tst_engine_tables.cc
    # A staged corpus is installed at startup and never beside the old
    # database's WAL - the field failure of 2026-09-23. Writes its own files.
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/update/tst_pending_corpus.cc
    # Download debris: removed by its job, at exit, or by the next start
    # after a crash - never out from under a live process.
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/update/tst_scratch.cc
)

set(TESTCASE_VERB_CONJ
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/morph/tst_conj.cc
)

set(TESTCASE_UNICODE
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/nihongo/tst_unicode_convert.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/nihongo/tst_furigana.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/nihongo/tst_pitch_accent.cc
    # Spec 023: the practice page's words do what they are there for, checked
    # against the dictionaries. Found the card's wrong-reading accent bug.
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/nihongo/tst_practice_words.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/nihongo/tst_kanji_strokes.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/nihongo/tst_kanji_similarity.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/nihongo/tst_look_alikes.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/nihongo/tst_sense_tags.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/nihongo/tst_stemmer.cc
    # The reference-cell parser under the card's opposites (spec 021).
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/nihongo/tst_antonym_ref.cc
    # The relationship queries, against the real corpus (spec 021).
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/nihongo/tst_jmdict_relationships.cc
    # KanjiVG's nesting, flattened to strokes and groups.
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/nihongo/tst_stroke_groups.cc
)

set(TESTCASE_SETTINGS
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/settings/tst_settings_manager.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/settings/tst_path_overrides.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/settings/tst_unicode_paths.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/settings/tst_self_path.cc
)
set(TESTCASE_GRAMMAR
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/grammar/tst_word_analyzer.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/grammar/tst_grammar_terms.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/grammar/tst_lattice_costs.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/grammar/tst_word_joins.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/grammar/tst_constructions.cc
    # One surface, three lemmas: stemmer, analyzer, card (GRAMMAR-CPP-SWEEP 2026-09-29).
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/grammar/tst_lemma_parity.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/grammar/tst_conjugated_forms.cc
    # The grammar corpus against the analyzer and the card (spec 030); the Lua half is test_grammar_corpus.lua.
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/grammar/tst_grammar_corpus.cc
    # The conjugation table and the generated-form match, row by row, with no
    # dictionary: which forms, their names and grammar come from Lua
    # (inflection/conjugation_tables.lua), and this holds C++ to them.
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/grammar/tst_conjugation_tables.cc
)

set(TESTCASE_LUABIND
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/luabind/tst_lua_facade.cc
    # The profiler's own cost, so it cannot quietly become the bottleneck
    # it exists to find (#380).
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/metrics/tst_profiler.cc
)

set(TESTCASE_ANKICONNECT
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/anki/tst_ac_json.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/anki/tst_ac_protocol.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/anki/tst_ac_note_type.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/anki/tst_ac_dedup.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/anki/tst_ac_contract.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/anki/tst_ac_store.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/anki/tst_ac_session.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/anki/tst_ac_json_fuzz.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/anki/tst_ac_store_stress.cc
)

# UI logic without a UI: popup text geometry (click targets, highlight spans).
# popup_text.cc has no GLFW/ImGui/Lua dependencies, so it compiles straight
# into the test binary.
set(TESTCASE_UI
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/tst_popup_text.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/tst_popup_interaction.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/tst_furigana_layout.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/tst_word_card_model.cc
    # Spec 025: the Japanese text widget's layout and its vertical-form
    # table, renderer-free like the ruby layout above them.
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/tst_jtext_layout.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/tst_font_tables.cc
    # Spec 022: the reading strip's decisions - placement, wrapping, the
    # familiarity rule, what the translation line may claim. kaiwa_app has no
    # GUI test harness, so these ARE the strip's tests; all three modules are
    # deliberately renderer-free so they compile in here.
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/tst_watch_stability.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/tst_reading_strip.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/tst_familiarity.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/tst_translation_source.cc
    # Spec 022 US3: the card's relationships, from the search layer alone,
    # and what its Save decides without Anki.
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/tst_word_relationships.cc
    # Spec 022 US4: the translation line's two sources - the exact sentence
    # in the corpus, and a configured translator, including one not there.
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/tst_translation_worker.cc
    # Spec 065: hearing in Watch - the worker against a fake helper and fake sound.
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/tst_watch_hearing.cc
    # Spec 022 US5: which voice speaks Japanese. The COM half needs a sound
    # card and a language pack; the CHOICE does not, and that is where a
    # wrong answer would be silent - an English voice reading kana sounds
    # like something.
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/tst_speech.cc
    # Which entries a lookup answers with, and in what order. kaiwa_snippet.cc
    # is renderer-free — it reaches the corpus and the tokenizer, not a
    # window — so the card's RANKING compiles in here and can be checked
    # against the real dictionary.
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/tst_snippet_ranking.cc
    # What the application greets you with after an install or an update.
    # Renderer-free like the rest of cpp/ui: the version arithmetic and the
    # changelog parser are where this feature can actually be wrong.
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/tst_release_notes.cc
    # Spec 032: every refusal code has its phrases in every language.
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/tst_refusals.cc
    # Spec 023, the focus tour: which step is current, what moves it on,
    # what the record says - and where the caption goes so that it never
    # covers what it points at. Both modules are window-free.
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/tst_tour_model.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/tst_tour_script.cc
    # Spec 031, the tour on a pretend screen: its mock set and the
    # demonstrations' timeline, which carry no window.
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/tst_tour_mock.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/tst_tour_timeline.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/tst_tour_screen.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/tst_tour_keys.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/tst_tour_views.cc
    # Spec 024, interface languages: the file format, plural rules, the
    # gate, and the lookup itself, against small languages built in the
    # tests and against the files actually compiled in.
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/tst_lang_table.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/tst_ui_text.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/lang_table.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/ui_text.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/tour_model.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/tour_script.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/tour/tour_mock.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/tour/tour_timeline.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/tour/tour_screen_state.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/tour/tour_keys.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/tour/tour_views.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/tour/tour_chapters.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/tour/tour_demos.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/release_notes.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/refusals.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/kaiwa_snippet.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/speech.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/watch_stability.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/reading_strip.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/familiarity.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/translation_source.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/popup_text.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/popup_interaction.cc
    # Ruby layout is deliberately renderer-free (#289 §3) — it takes a text
    # measuring function, so it compiles into the tests without ImGui or GL.
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/furigana_layout.cc
    # Spec 025: the widget's layout and form table are renderer-free for
    # the same reason; the drawing half lives in the UI host only.
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/jtext/jtext_layout.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/jtext/font_tables.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/jtext/vertical_orientation.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/jtext/vertical_font.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/card_details.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/word_card_model.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/word_relationships.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/flashcard_save.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/translation_worker.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/watch_hearing.cc
)

# Spec 026: the platform boundary's portable rules - the event queue,
# hotkey combos and each system's key codes, the command channel's
# grammar, where files live on each system. The OS halves are checked
# where an OS is (Linux CI under Xvfb, and the live checklists).
set(TESTCASE_PLATFORM
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/platform/tst_events.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/platform/tst_combo.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/platform/tst_command_channel.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/platform/tst_locations.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/platform/tst_install_mode.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/platform/tst_crash_dumps.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/platform/tst_migration.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/platform/tst_fatal.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/platform/tst_session_rules.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/platform/tst_input_region.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/platform/tst_capture_mapping.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/platform/tst_hearing_audio.cc
)
# The lock and the command channel are Linux's and macOS's (spec 028 T010);
# the test reaches the pieces through their internal header.
if(UNIX AND NOT ANDROID)
  list(APPEND TESTCASE_PLATFORM ${CMAKE_CURRENT_SOURCE_DIR}/cpp/platform/tst_instance_unix.cc)
  list(APPEND TESTCASE_PLATFORM ${CMAKE_CURRENT_SOURCE_DIR}/cpp/platform/tst_locale_posix.cc)
  list(APPEND TESTCASE_PLATFORM ${CMAKE_CURRENT_SOURCE_DIR}/cpp/platform/tst_child.cc)
endif()
if(UNIX AND NOT APPLE AND NOT ANDROID)
  list(APPEND TESTCASE_PLATFORM ${CMAKE_CURRENT_SOURCE_DIR}/cpp/platform/tst_desktop_entry.cc)
endif()
# The Windows Child (spec 065 W1) against child_helper, which stands in for
# cat, sh and sleep (defined below, with the test target).
if(WIN32)
  list(APPEND TESTCASE_PLATFORM ${CMAKE_CURRENT_SOURCE_DIR}/cpp/platform/tst_child_win32.cc)
endif()

set(TESTCASE_TOKENIZER
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/tokenizer/tst_max_match.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/tokenizer/tst_tokenizer_charclass.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/tokenizer/tst_tokenizer_bidir.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/tokenizer/tst_tokenizer_integration.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/tokenizer/tst_tokenizer_corpus.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/tokenizer/tst_segmenter.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/tokenizer/tst_tokenizer_compounds.cc
)

# AnkiConnect internal sources compiled directly into the test binary.
#
# Not a workaround for export-all (#300): these classes live under cpp/ and are
# deliberately NOT part of the ABI, so they are unreachable from outside the
# DLL by design. Compiling them into the test binary is how internals get
# tested without widening the public surface for test convenience.
#
# The cost is that these translation units exist twice in a running test
# process — once in kaiwa_core.dll, once in the exe. That is only safe while
# they hold no mutable process state, which was checked: everything static in
# them is either a static *function* or a constexpr constant. Adding a
# file-scope variable or a function-local static here would give the DLL and
# the test binary separate copies, and ac_store owns database state, so that
# would be a real bug rather than a tidiness issue.
set(ANKI_CORE_DIR ${CMAKE_SOURCE_DIR}/src/kaiwa_core/cpp/nihongo/anki)
set(ANKI_INTERNAL_SRCS
    ${ANKI_CORE_DIR}/ac_json.cc
    ${ANKI_CORE_DIR}/ac_protocol.cc
    ${ANKI_CORE_DIR}/ac_store.cc
    ${ANKI_CORE_DIR}/ac_session.cc
)

# kaiwa_cli's own sources (spec 038): the answer envelope and the line
# reader, compiled in as the Anki internals are; the CLI's directory is
# configured after this one, so a library target would not exist yet.
set(CLI_INTERNAL_SRCS
    ${CMAKE_SOURCE_DIR}/src/kaiwa_cli/answers.cc
    ${CMAKE_SOURCE_DIR}/src/kaiwa_cli/lines.cc
)
set(TESTCASE_CLI
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/cli/tst_answers.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/cli/tst_lines.cc
)

# The reference-cell parser, internal to the core like the Anki sources
# above, with the same caveat: it holds no process state.
set(NIHONGO_INTERNAL_SRCS
    ${CMAKE_SOURCE_DIR}/src/kaiwa_core/cpp/nihongo/antonym_ref.cc
    # The JMdict surface map's reader (spec 038): constants only.
    ${CMAKE_SOURCE_DIR}/src/kaiwa_core/cpp/nihongo/search/impl/jmdict_surfaces.cc
)

set(ALL_TESTS
    ${TESTCASE_KANA_MANIP}
    ${TESTCASE_USER_NOTES}
    ${TESTCASE_DICT_SEARCH}
    ${TESTCASE_DICT_UPDATE}
    ${TESTCASE_VERB_CONJ}
    ${TESTCASE_UNICODE}
    ${TESTCASE_SETTINGS}
    ${TESTCASE_GRAMMAR}
    ${TESTCASE_LUABIND}
    ${TESTCASE_ANKICONNECT}
    ${TESTCASE_TOKENIZER}
    ${TESTCASE_UI}
    ${TESTCASE_PLATFORM}
    ${TESTCASE_CLI}
)

# The Anki header claims C; compiling it as C11 keeps the claim true
# (#366). An object library is enough — the file declares, never calls.
add_library(ac_c_contract OBJECT ${CMAKE_CURRENT_SOURCE_DIR}/c/ac_contract.c)
set_target_properties(ac_c_contract PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_include_directories(ac_c_contract PRIVATE ${CMAKE_SOURCE_DIR}/src/kaiwa_core/include)
kaiwa_strict_warnings(ac_c_contract)

add_executable(KaiwaCPP_tests main.cc ${ALL_TESTS} ${ANKI_INTERNAL_SRCS} ${NIHONGO_INTERNAL_SRCS} ${CLI_INTERNAL_SRCS} ${GTestFiles})
# The applications' manifest, UTF-8 code page included, so the tests run
# under the code page the applications do (spec 027 T001).
kaiwa_windows_manifest(KaiwaCPP_tests)
kaiwa_embed_languages(KaiwaCPP_tests
  "${CMAKE_SOURCE_DIR}/src/kaiwa_app/release_notes.cc"
  "${CMAKE_SOURCE_DIR}/src/kaiwa_app/tour/tour_mock.cc")
kaiwa_embed_release_notes(KaiwaCPP_tests)
kaiwa_embed_tour_mock(KaiwaCPP_tests)
add_dependencies(KaiwaCPP_tests ac_c_contract)

target_include_directories(KaiwaCPP_tests PUBLIC 
    ${CMAKE_SOURCE_DIR}/src/kaiwa_platform  # posix/instance_unix.hh (spec 026 T029, spec 028 T010)
    ${CMAKE_SOURCE_DIR}/src/kaiwa_core/include  # Public API headers
    ${CMAKE_SOURCE_DIR}/src/kaiwa_core/include/nihongo/anki  # AnkiConnect public headers
    ${CMAKE_SOURCE_DIR}/src/kaiwa_core/cpp  # Internal source headers (ac_store.hh, etc.)
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app  # popup_text.hh (UI logic tests)
    ${CMAKE_SOURCE_DIR}/src/kaiwa_cli  # answers.hh, lines.hh (spec 038)
)
# Vendored: system headers, so our warnings stay on our code.
target_include_directories(KaiwaCPP_tests SYSTEM PUBLIC
    ${GTestIncludes}
    ${CMAKE_SOURCE_DIR}/externals/curl/include  # For vendored libcurl
    ${CMAKE_SOURCE_DIR}/externals/picosha2  # SHA256 for model updater tests
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/readerwriterqueue  # kaiwa_snippet.hh's queue
    ${CMAKE_SOURCE_DIR}/src/kaiwa_app/imgui  # tour_keys.hh: ImGui's key constants only, nothing linked
)
kaiwa_strict_warnings(KaiwaCPP_tests)

# Find threads for Crow
find_package(Threads REQUIRED)

# The analyser's own tests (spec 034 US4, contracts/analyser-boundary.md):
# on mocks, linking kaiwa_analyser alone, so they build and run without the
# corpus, Lua or the application (-DKAIWA_LENS_WITH_APP=OFF).
add_executable(analyser_tests
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/analyser/main.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/analyser/tst_lemmatizer.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/analyser/tst_joins_tables.cc)
target_include_directories(analyser_tests PRIVATE ${GTestIncludes})
target_link_libraries(analyser_tests PRIVATE kaiwa_analyser kaiwa_gtest)
set_target_properties(analyser_tests PROPERTIES PREFIX "")

# ── CTest wiring (issue #263) ────────────────────────────────────────────────
# The C++ suite runs from the runtime output dir (kaiwa_core.dll lives there);
# DB-dependent fixtures skip themselves when the corpus is absent.
add_test(NAME cpp_tests
    COMMAND KaiwaCPP_tests
    WORKING_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY})
add_test(NAME analyser_tests
    COMMAND analyser_tests
    WORKING_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY})

# Lua suites run through the embedded runtime via kaiwa_cli. They dofile()
# sources relative to the repository root, so that is the working directory.
#
# Every suite comes from tests/lua/suites.txt, the one inventory CI reads
# too. Six were registered here by hand, nine ran in CI and twenty existed
# on disk (repo review 2026-09-14, R08); now a suite is either in the
# manifest and everywhere, or nowhere and visibly so. Each test carries its
# requirement as a CTest label, so `ctest -L none` is the dictionary-free
# run and `ctest -L corpus` the one that needs the downloaded dictionaries
# (those self-skip with exit 0 when the corpus is absent, as before).
set(_kaiwa_lua_manifest ${CMAKE_CURRENT_SOURCE_DIR}/lua/suites.txt)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_kaiwa_lua_manifest})
file(STRINGS ${_kaiwa_lua_manifest} _kaiwa_lua_suites REGEX "^[a-z0-9_]+[ \t]+(none|corpus)[ \t]*$")
foreach(_line IN LISTS _kaiwa_lua_suites)
    string(REGEX MATCH "^([a-z0-9_]+)[ \t]+(none|corpus)" _unused "${_line}")
    set(_suite ${CMAKE_MATCH_1})
    set(_needs ${CMAKE_MATCH_2})
    if(NOT EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/lua/${_suite}.lua)
        message(FATAL_ERROR "tests/lua/suites.txt names ${_suite}, but tests/lua/${_suite}.lua does not exist")
    endif()
    string(REGEX REPLACE "^test_" "lua_" _name ${_suite})
    add_test(NAME ${_name}
        COMMAND KAIWA_CLI script tests/lua/${_suite}.lua
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    set_tests_properties(${_name} PROPERTIES LABELS "lua;${_needs}")
endforeach()
list(LENGTH _kaiwa_lua_suites _kaiwa_lua_count)
message(STATUS "Lua suites registered from tests/lua/suites.txt: ${_kaiwa_lua_count}")
target_link_libraries(KaiwaCPP_tests PUBLIC
    kaiwa_gtest
    kaiwa_platform_core
    KAIWA_CORE
    tinyLog
    nlohmann_json::nlohmann_json  # translation_worker.cc, compiled in here, parses JSON
    SQLiteCpp  # For AnkiConnect internal tests (ac_store)
    Threads::Threads  # std::thread in the store and session tests
    libcurl  # Vendored libcurl for HTTP testing
    # tst_lua_facade.cc says it "needs no lua_State access from the test
    # binary (see #300)", and that was true of the code it was written
    # against. It is not true of the build: LuaTableFacade::callInternal is a
    # template in lua_facade.hh, so it instantiates in THIS translation unit
    # and calls lua_getfield, lua_pcallk and a dozen more directly.
    #
    # It linked anyway until now only because kaiwa_core.dll's import library
    # happened to carry the whole Lua C API - the leak the comment beside
    # KAIWA_CORE's visibility settings claims does not exist. Building Lua as
    # a CMake target (#381) stopped that leak, which is the documented intent,
    # and left this dependency with nowhere to resolve from.
    #
    # Naming it is the honest fix for now. The one that matches #300 is to
    # move the template body behind the ABI so the facade really is the only
    # thing a consumer needs; that is a change to the Lua boundary, not to
    # the MSVC build.
    liblua
)

if(WIN32)
    # speech.cc, compiled in here, is only the pure voice choice now; the
    # SAPI half is the platform's (spec 026 T021), so no ole32 or sapi.
    target_link_libraries(KaiwaCPP_tests PRIVATE ws2_32 mswsock)
endif()

# Spec 025 R12: tst_font_tables reads the bundled font and holds the reader
# against fontTools' reading of it.
target_compile_definitions(KaiwaCPP_tests PRIVATE
    KAIWA_BUNDLED_FONT="${CMAKE_SOURCE_DIR}/fonts/NotoSansJP-Regular.ttf"
    KAIWA_FONT_VERTICAL_EXPECT="${CMAKE_SOURCE_DIR}/tests/data/jtext/font-vertical-expect.txt")

set_target_properties(KaiwaCPP_tests PROPERTIES PREFIX "")
set_target_properties(KaiwaCPP_tests PROPERTIES OUTPUT_NAME "cpp_tests")

# watch_hearing.cc, compiled in above, reaches the system's hearing service
# by default; that lives in kaiwa_platform, which this program does not link.
# Its tests hand it their own sound, so the service that says "unsupported"
# is all the linker needs. MSVC and GNU ld both insist (spec 065, found on
# the first Windows build of the branch).
if(NOT APPLE)
  target_sources(KaiwaCPP_tests PRIVATE ${CMAKE_SOURCE_DIR}/src/kaiwa_platform/common/hearing_unsupported.cc)
endif()

if(WIN32)
  add_executable(child_helper ${CMAKE_CURRENT_SOURCE_DIR}/cpp/platform/child_helper.cc)
  add_dependencies(KaiwaCPP_tests child_helper)
  target_compile_definitions(KaiwaCPP_tests PRIVATE KAIWA_CHILD_HELPER="$<TARGET_FILE:child_helper>")
endif()

# The speech helper as the Hear worker's tests need it, on every system
# (tst_watch_hearing.cc): a program that says kaiwa_asr's lines and recognises
# nothing.
add_executable(fake_asr ${CMAKE_CURRENT_SOURCE_DIR}/cpp/ui/fake_asr.cc)
add_dependencies(KaiwaCPP_tests fake_asr)
target_compile_definitions(KaiwaCPP_tests PRIVATE KAIWA_FAKE_ASR="$<TARGET_FILE:fake_asr>")

#gtest_discover_tests(KaiwaCPP_tests)

# Spec 032 T031-T034: the Mac's services against the real system, on the
# owner's Mac through tools/macos_suites.sh (there is no macOS CI job).
if(TARGET kaiwa_platform AND APPLE)
    add_executable(platform_macos_tests main.cc ${CMAKE_CURRENT_SOURCE_DIR}/cpp/platform/tst_macos_services.cc)
    target_include_directories(platform_macos_tests PRIVATE
        ${CMAKE_SOURCE_DIR}/src/kaiwa_platform
        ${CMAKE_SOURCE_DIR}/src/kaiwa_core/include
        ${CMAKE_SOURCE_DIR}/src/kaiwa_core/cpp)
    target_include_directories(platform_macos_tests SYSTEM PRIVATE ${GTestIncludes})
    kaiwa_strict_warnings(platform_macos_tests)
    target_link_libraries(platform_macos_tests PRIVATE kaiwa_gtest kaiwa_platform KAIWA_CORE tinyLog glfw)
endif()

# Spec 026 T055, T056: the Linux services against a real X server and a real
# bus. A binary of its own, because it needs the platform's OS half (and so
# GLFW and the application icon the tray shows); it runs only on a private
# virtual display and a private bus - xvfb-run with KAIWA_PRIVATE_X_DISPLAY=1,
# dbus-run-session with KAIWA_PRIVATE_BUS=1 - and skips anywhere else.
if(TARGET kaiwa_platform AND UNIX AND NOT APPLE AND NOT ANDROID)
    find_package(X11 REQUIRED)
    if(NOT TARGET X11::Xtst)
        message(FATAL_ERROR "platform_linux_tests needs libXtst (libxtst-dev)")
    endif()
    # T068/T069: the portal clients against a fake portal on the same bus.
    add_executable(platform_linux_tests main.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/cpp/platform/tst_x11_services.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/cpp/platform/tst_sni_tray.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/cpp/platform/tst_portals.cc
        # Spec 032 T016: speech-dispatcher against a stand-in library.
        ${CMAKE_CURRENT_SOURCE_DIR}/cpp/platform/tst_speechd.cc
        # Spec 032 T019: the session lock against a fake logind.
        ${CMAKE_CURRENT_SOURCE_DIR}/cpp/platform/tst_logind.cc)
    kaiwa_embed_icon(platform_linux_tests "${CMAKE_SOURCE_DIR}/installer/kaiwa.ico" kaiwa)
    target_include_directories(platform_linux_tests PRIVATE
        ${CMAKE_SOURCE_DIR}/src/kaiwa_platform
        ${CMAKE_SOURCE_DIR}/src/kaiwa_core/include
        ${CMAKE_SOURCE_DIR}/src/kaiwa_core/cpp)
    target_include_directories(platform_linux_tests SYSTEM PRIVATE ${GTestIncludes})
    kaiwa_strict_warnings(platform_linux_tests)
    # The tray test drives the bus itself (a fake watcher, a client).
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(DBUS1_TESTS REQUIRED IMPORTED_TARGET dbus-1)
    target_link_libraries(platform_linux_tests PRIVATE
        kaiwa_gtest kaiwa_platform KAIWA_CORE tinyLog glfw X11::X11 X11::Xext X11::Xtst Threads::Threads
        PkgConfig::DBUS1_TESTS)
endif()
