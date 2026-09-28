# Kotoba Battle as its own application (#360 phase 1).
#
# Same battle window, stroke widget, lookup pipeline and dictionary-update
# flow kaiwa_app compiles — different shell, no OCR anywhere near it. The
# game gets its own process, its own config, its own corpus; kaiwa_app's
# tray entry launches this executable instead of hosting the game.

cmake_minimum_required(VERSION 3.21)

project(KOTOBA_APP VERSION 0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(WIN32)
  add_definitions("-D_CRT_SECURE_NO_WARNINGS")
  add_definitions("-D_CRT_NONSTDC_NO_DEPRECATE")
endif()

# The GUI toolkit sources live in kaiwa_app's tree; glfw's target is added
# there (this directory is only ever built alongside it).
set(KAIWA_APP_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../kaiwa_app)

set(IMGUI
  # imgui and glad come from the shared kaiwa_imgui library (built once
  # by cmake/imgui_shared.cmake) rather than being compiled again here.
)

add_executable(KOTOBA_APP
  ${IMGUI}
  main.cc
  # Shared with kaiwa_app, compiled as-is: the game window is a pure view
  # over the engine, and these four have no OCR dependencies.
  ${KAIWA_APP_DIR}/kotoba_battle_window.cc
  ${KAIWA_APP_DIR}/learn_screen.cc
  ${KAIWA_APP_DIR}/kanji_stroke_widget.cc
  ${KAIWA_APP_DIR}/kaiwa_snippet.cc
  # kaiwa_snippet refuses text with no Japanese in it, by popup_text's rule.
  ${KAIWA_APP_DIR}/popup_text.cc
  ${KAIWA_APP_DIR}/update_window.cc
  # The palette only - the game applies no application style (see main.cc).
  ${KAIWA_APP_DIR}/kaiwa_theme.cc
  # The shared screens look their text up (spec 024). The game itself is
  # not translated and never calls KaiwaUI::Text::init(), so they answer
  # in English here.
  ${KAIWA_APP_DIR}/lang_table.cc
  ${KAIWA_APP_DIR}/ui_text.cc
  # The bundled fonts, loaded as the OCR app loads them: FreeType, the
  # fallback merged, ink-less characters drawn as nothing (app_fonts.hpp).
  ${KAIWA_APP_DIR}/app_fonts.cc
  ${KAIWA_APP_DIR}/jtext/glyph_alias_loader.cc
  $<$<PLATFORM_ID:Windows>:${CMAKE_CURRENT_SOURCE_DIR}/kotoba_app.rc>
)
kaiwa_embed_languages(KOTOBA_APP)
# The window icon on Linux; Windows has it from the .rc (spec 026 T029).
kaiwa_embed_icon(KOTOBA_APP "${CMAKE_CURRENT_SOURCE_DIR}/kotoba.ico" kotoba)
# The Linux package (spec 026 T043): cmake --build build --target kotoba_appimage
kaiwa_add_appimage(TARGET KOTOBA_APP NAME KotobaBattle ID org.kaiwalens.KotobaBattle ICONS kotoba
                   OUTPUT_TARGET kotoba_appimage)
kaiwa_embed_fonts(KOTOBA_APP)
separate_release_and_debug(KOTOBA_APP)

target_include_directories(KOTOBA_APP PUBLIC
  ${KAIWA_APP_DIR}
  ${CMAKE_CURRENT_SOURCE_DIR}
)
target_include_directories(KOTOBA_APP SYSTEM PUBLIC
  ${KAIWA_APP_DIR}/imgui
  ${KAIWA_APP_DIR}/glfw/include
  ${KAIWA_APP_DIR}/readerwriterqueue
)
kaiwa_strict_warnings(KOTOBA_APP)
kaiwa_windows_manifest(KOTOBA_APP)
add_dependencies(KOTOBA_APP Fonts)

set_target_properties(KOTOBA_APP PROPERTIES OUTPUT_NAME "kotoba_app")

# Windowed subsystem: a game should not open a console behind itself.
if(MSVC)
  target_link_options(KOTOBA_APP PRIVATE /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup)
else()
  set_target_properties(KOTOBA_APP PROPERTIES WIN32_EXECUTABLE TRUE)
endif()

if(WIN32)
  target_link_libraries(KOTOBA_APP PUBLIC kaiwa_platform kaiwa_imgui glfw opengl32)
else()
  find_package(OpenGL REQUIRED)
  target_link_libraries(KOTOBA_APP PUBLIC kaiwa_platform kaiwa_imgui glfw OpenGL::GL ${CMAKE_DL_LIBS})
endif()

target_compile_definitions(KOTOBA_APP PRIVATE
  $<$<CONFIG:Debug>:KAIWA_APP_DEBUG>
  $<$<NOT:$<CONFIG:Debug>>:KAIWA_APP_RELEASE>)

# ── Automated UI tests (#376) ────────────────────────────────────────────
# The same battle window, hosted by imgui_test_engine instead of a player.
# A separate target because the engine hooks must be compiled INTO imgui
# (IMGUI_ENABLE_TEST_ENGINE), and the shipping game must not carry them.
# License: Dear ImGui Test Engine License (free under $2M turnover) —
# src/kaiwa_app/imgui_test_engine/LICENSE.txt, noted for #292.
set(IMGUI_TEST_ENGINE
  ${KAIWA_APP_DIR}/imgui_test_engine/imgui_te_engine.cpp
  ${KAIWA_APP_DIR}/imgui_test_engine/imgui_te_context.cpp
  ${KAIWA_APP_DIR}/imgui_test_engine/imgui_te_coroutine.cpp
  ${KAIWA_APP_DIR}/imgui_test_engine/imgui_te_exporters.cpp
  ${KAIWA_APP_DIR}/imgui_test_engine/imgui_te_perftool.cpp
  ${KAIWA_APP_DIR}/imgui_test_engine/imgui_te_ui.cpp
  ${KAIWA_APP_DIR}/imgui_test_engine/imgui_te_utils.cpp
  ${KAIWA_APP_DIR}/imgui_test_engine/imgui_capture_tool.cpp
)

# This target CANNOT use the shared kaiwa_imgui library: the engine's
# hooks are compiled into imgui itself via IMGUI_ENABLE_TEST_ENGINE, so
# it needs its own copy with a different macro set. imgui_demo.cpp is
# here and not in the shared library because ShowMetricsWindow lives in
# it and imgui_te_ui.cpp calls it.
set(IMGUI_FOR_TEST_ENGINE
  ${KAIWA_APP_DIR}/imgui/imgui.cpp
  ${KAIWA_APP_DIR}/imgui/imgui_demo.cpp
  ${KAIWA_APP_DIR}/imgui/imgui_draw.cpp
  ${KAIWA_APP_DIR}/imgui/imgui_tables.cpp
  ${KAIWA_APP_DIR}/imgui/imgui_widgets.cpp
  ${KAIWA_APP_DIR}/imgui/misc/cpp/imgui_stdlib.cpp
  ${KAIWA_APP_DIR}/imgui/misc/freetype/imgui_freetype.cpp
  ${KAIWA_APP_DIR}/imgui/backends/imgui_impl_glfw.cpp
  ${KAIWA_APP_DIR}/imgui/backends/imgui_impl_opengl3.cpp
  ${KAIWA_APP_DIR}/glad/glad.c
)

add_executable(KOTOBA_UI_TESTS
  ${IMGUI_FOR_TEST_ENGINE}
  ${IMGUI_TEST_ENGINE}
  ui_tests_main.cc
  ${KAIWA_APP_DIR}/kotoba_battle_window.cc
  ${KAIWA_APP_DIR}/learn_screen.cc
  ${KAIWA_APP_DIR}/kanji_stroke_widget.cc
  ${KAIWA_APP_DIR}/kaiwa_snippet.cc
  ${KAIWA_APP_DIR}/update_window.cc
  # The palette only - the game applies no application style (see main.cc).
  ${KAIWA_APP_DIR}/kaiwa_theme.cc
  # Not a game window. It is hosted here because this is the only loop in
  # the tree with a GL context and the test engine attached, and because
  # its three messages each crashed the application until 2026-09-18 with
  # nothing able to catch it. Hosting it was impossible while every window
  # opened its own frame; now that the loop owns the frame, it is four
  # lines of CMake.
  ${KAIWA_APP_DIR}/app_update_window.cc
  # Same reasoning: the word card is a kaiwa_app surface, and #385 rebuilt
  # it with nothing able to watch. SnippetProcessor::addSnippet gives the
  # harness a way to put a real word in it.
  ${KAIWA_APP_DIR}/word_info_window.cc
  ${KAIWA_APP_DIR}/furigana_layout.cc
  ${KAIWA_APP_DIR}/jtext/jtext_layout.cc
  ${KAIWA_APP_DIR}/jtext/font_tables.cc
  ${KAIWA_APP_DIR}/jtext/vertical_orientation.cc
  ${KAIWA_APP_DIR}/jtext/vertical_font.cc
  ${KAIWA_APP_DIR}/jtext/jtext_widget.cc
  ${KAIWA_APP_DIR}/jtext/glyph_alias_loader.cc
  ${KAIWA_APP_DIR}/app_fonts.cc
  # Spec 025 US2: the capture popups as widgets. Headless here - no host
  # window, drawn into the test host's own window - so every behaviour
  # short of the window itself is tested (research R10).
  ${KAIWA_APP_DIR}/popup_host_window.cc
  ${KAIWA_APP_DIR}/ocr_popups.cc
  ${KAIWA_APP_DIR}/popup_interaction.cc
  ${KAIWA_APP_DIR}/word_card_model.cc
  ${KAIWA_APP_DIR}/word_relationships.cc
  ${KAIWA_APP_DIR}/flashcard_save.cc
  ${KAIWA_APP_DIR}/popup_text.cc
  # The reading strip's drawing half (spec 022, T016). Hosted for the same
  # reason the word card is: kaiwa_app has no GUI harness, and everything
  # this file does that could break needs a live font to break against.
  # The three modules under it are the decisions it draws, already covered
  # renderer-free by cpp_tests; they are here because it links to them.
  ${KAIWA_APP_DIR}/reading_strip_window.cc
  ${KAIWA_APP_DIR}/reading_strip.cc
  ${KAIWA_APP_DIR}/familiarity.cc
  ${KAIWA_APP_DIR}/translation_source.cc
  # The tour and the what's-new panel. Hosted for the same reason as the
  # rest: they are shown once, on a machine nobody is watching, and a
  # greeting that draws nothing is indistinguishable from no greeting.
  ${KAIWA_APP_DIR}/welcome_window.cc
  ${KAIWA_APP_DIR}/release_notes.cc
  # The focus tour (spec 023). Its decisions are covered renderer-free in
  # cpp_tests; what only a real desktop can show - the dim's hole, the
  # caption beside and never on the lit thing, the windows never taking
  # focus - is checked here, on the real windows.
  ${KAIWA_APP_DIR}/focus_tour.cc
  # ImGui windows of their own on every system (spec 026 T079-T080, R9).
  ${KAIWA_APP_DIR}/host_window.cc
  ${KAIWA_APP_DIR}/capture_toast.cc
  ${KAIWA_APP_DIR}/focus_layer.cc
  ${KAIWA_APP_DIR}/practice_page.cc
  ${KAIWA_APP_DIR}/tour_anchors.cc
  ${KAIWA_APP_DIR}/tour_model.cc
  ${KAIWA_APP_DIR}/tour_layout.cc
  ${KAIWA_APP_DIR}/tour_script.cc
  # Spec 024: the interface text lookup, so every hosted screen can run in
  # any language, the pseudo-language included (--language).
  ${KAIWA_APP_DIR}/lang_table.cc
  ${KAIWA_APP_DIR}/ui_text.cc
  # ...and the rest of kaiwa_app's screens, so the pseudo-language pass
  # (spec 024, FR-015) sees every one of them, not only those an earlier
  # feature happened to host. KAIWA_HAS_PADDLEOCR is not defined here,
  # so Settings compiles without its OCR section, as kaiwa_app does in a
  # build without OpenCV.
  ${KAIWA_APP_DIR}/settings_window.cc
  ${KAIWA_APP_DIR}/first_run_window.cc
  ${KAIWA_APP_DIR}/dictionary_window.cc
  ${KAIWA_APP_DIR}/grammar_window.cc
  ${KAIWA_APP_DIR}/anki_deck_window.cc
  # Settings lists the bound shortcuts. The listener thread itself is
  # never started here; the file is linked for what Settings reads.
  ${KAIWA_APP_DIR}/hotkeys.cc
  # The tray menu and its window form (spec 026 T064): kaiwa_menu's test
  # draws the window from the real menu.
  ${KAIWA_APP_DIR}/tray.cc
  ${KAIWA_APP_DIR}/menu_window.cc
)
kaiwa_embed_languages(KOTOBA_UI_TESTS)
kaiwa_embed_icon(KOTOBA_UI_TESTS "${CMAKE_CURRENT_SOURCE_DIR}/kotoba.ico" kotoba)
kaiwa_embed_release_notes(KOTOBA_UI_TESTS)
kaiwa_embed_fonts(KOTOBA_UI_TESTS)

target_include_directories(KOTOBA_UI_TESTS PUBLIC
  ${KAIWA_APP_DIR}
  ${CMAKE_CURRENT_SOURCE_DIR}
)
target_include_directories(KOTOBA_UI_TESTS SYSTEM PUBLIC
  ${KAIWA_APP_DIR}/imgui
  ${KAIWA_APP_DIR}/imgui_test_engine
  ${KAIWA_APP_DIR}/glfw/include
  ${KAIWA_APP_DIR}/readerwriterqueue
)
# Its own imgui and the test engine are upstream code compiled in here.
kaiwa_strict_warnings(KOTOBA_UI_TESTS VENDORED_SOURCES ${IMGUI_FOR_TEST_ENGINE} ${IMGUI_TEST_ENGINE})
kaiwa_windows_manifest(KOTOBA_UI_TESTS)
add_dependencies(KOTOBA_UI_TESTS Fonts)
set_target_properties(KOTOBA_UI_TESTS PROPERTIES OUTPUT_NAME "kotoba_ui_tests")

# Console subsystem on purpose: the results ARE the output.
# comctl32: the popup host's hit-test subclass (SetWindowSubclass).
if(WIN32)
  target_link_libraries(KOTOBA_UI_TESTS PUBLIC kaiwa_platform glfw opengl32 shcore comctl32 freetype)
else()
  find_package(OpenGL REQUIRED)
  target_link_libraries(KOTOBA_UI_TESTS PUBLIC kaiwa_platform glfw OpenGL::GL freetype ${CMAKE_DL_LIBS})
endif()
target_compile_definitions(KOTOBA_UI_TESTS PRIVATE
  IMGUI_ENABLE_TEST_ENGINE
  IMGUI_TEST_ENGINE_ENABLE_COROUTINE_STDTHREAD_IMPL=1
  IMGUI_TEST_ENGINE_ENABLE_CAPTURE=0
  # Compiles appUpdateSetStateForTests, which reaches the update UI's three
  # states without a network call. Not defined for any shipping target.
  KAIWA_UI_TESTS
  # Spec 025 T031: the vertical-form judgement the kaiwa_jtext tests read.
  KAIWA_JTEXT_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../tests/data/jtext"
  $<$<CONFIG:Debug>:KAIWA_APP_DEBUG>
  $<$<NOT:$<CONFIG:Debug>>:KAIWA_APP_RELEASE>)

if(NOT MSVC)
  target_compile_options(KOTOBA_UI_TESTS PRIVATE
    $<$<CONFIG:Debug>:-ggdb;-Og>
    # -O3, IEEE arithmetic: the reasons are in cmake/ocr_shared.cmake.
    $<$<NOT:$<CONFIG:Debug>>:-O3;-fno-math-errno>)
  target_link_options(KOTOBA_UI_TESTS PRIVATE -Wl,--build-id)
endif()

if(MSVC)
  target_compile_options(KOTOBA_APP PRIVATE /bigobj)
else()
  target_compile_options(KOTOBA_APP PRIVATE
    $<$<CONFIG:Debug>:-ggdb;-Og>
    # -O3, IEEE arithmetic: the reasons are in cmake/ocr_shared.cmake.
    $<$<NOT:$<CONFIG:Debug>>:-O3;-fno-math-errno>)
  target_link_options(KOTOBA_APP PRIVATE -Wl,--build-id)
endif()
