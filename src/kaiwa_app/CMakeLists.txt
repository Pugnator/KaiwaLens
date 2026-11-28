cmake_minimum_required(VERSION 3.21)

project(KAIWA_APP VERSION 0.1 LANGUAGES C CXX)

include(ExternalProject)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# NOTE: We use the vendored libcurl target built from externals/curl,
# NOT system CURL. Do not add find_package(CURL) here.

set(app_icon_resource_windows ${CMAKE_CURRENT_SOURCE_DIR}/KAIWA_APP.rc)

if(WIN32)
  add_definitions("-D_CRT_SECURE_NO_WARNINGS")
  add_definitions("-D_CRT_NONSTDC_NO_DEPRECATE")
endif()

# PaddleOCR native OCR (ONNX Runtime). The sources are no longer listed
# here: they build once into the kaiwa_ocr library, which this app and
# both OCR test binaries link (cmake/ocr_shared.cmake).
# Nothing here can be missing any more: OpenCV was the one dependency that
# could be, and a missing one compiled OCR out (or failed the configure when
# KAIWA_REQUIRE_OCR asked for it, #294). It left on 2026-10-07 (spec 019);
# ONNX Runtime is fetched by the root list file, which fails there if it
# cannot be.
if(KAIWA_WITH_PADDLEOCR)
  set(OCR_NATIVE_SOURCES "")
  if(NOT TARGET kaiwa_ocr)
    include(${CMAKE_SOURCE_DIR}/cmake/ocr_shared.cmake)
  endif()
else()
  set(OCR_NATIVE_SOURCES "")
endif()

add_subdirectory(glfw)
add_subdirectory(readerwriterqueue)
include_directories(SYSTEM readerwriterqueue)

# Dear ImGui and glad are built ONCE, by cmake/imgui_shared.cmake, and
# linked by both shells - they were being compiled twice, ~70s a clean
# build (measured from ninja's log).
if(NOT TARGET kaiwa_imgui)
  include(${CMAKE_SOURCE_DIR}/cmake/imgui_shared.cmake)
endif()
set(IMGUI)

if(WIN32)
  set(KAIWA_APP_RESOURCES kaiwa.rc)
else()
  set(KAIWA_APP_RESOURCES)
endif()

set(CPPSRC
  ${IMGUI}
  ${OCR_NATIVE_SOURCES}
  kaiwa_theme.cc
  # Spec 024: the interface text lookup. lang_table decides and carries no
  # window, so tests/cpp/ui compiles it directly; ui_text owns the state.
  lang_table.cc
  ui_text.cc
  main.cc
  window.cc
  hotkeys.cc
  capture_permission.cc
  tray.cc
  menu_window.cc
  ocr_overlay_window.cc
  popup_text.cc
  furigana_layout.cc
  # Spec 025: the one Japanese text widget - layout (renderer-free), the
  # vertical form table, and the ImGui drawing over them.
  jtext/jtext_layout.cc
  jtext/font_tables.cc
  jtext/vertical_orientation.cc
  jtext/vertical_font.cc
  jtext/jtext_widget.cc
  jtext/glyph_alias_loader.cc
  app_fonts.cc
  popup_host_window.cc
  ocr_popups.cc
  popup_draw.cc
  kanji_stroke_widget.cc
  kanji_stroke_draw.cc
  card_pitch.cc
  card_body.cc
  word_card_model.cc
  word_relationships.cc
  flashcard_save.cc
  popup_interaction.cc
  # Spec 022: the reading strip. The three modules below decide; the window
  # draws. They carry no ImGui, so tests/cpp/ui can compile them directly.
  release_notes.cc
  refusals.cc
  watch_lock.cc
  # Spec 067: the screen text cache's mode (its core is in kaiwa_ocr), and
  # its reads on the recogniser's background lane.
  screen_text/session.cc
  screen_text/reader.cc
  screen_text/own_windows.cc
  screen_text/badge.cc
  # Spec 068: Lens Mode, the annotator and the lens's window.
  screen_text/annotator.cc
  screen_text/lens.cc
  welcome_window.cc
  # The tour's step machine and the setting keys its captions name.
  tour_model.cc
  tour_script.cc
  # Spec 031: the tour on a pretend screen. tour/ holds what it is made
  # of; check_tour_isolation.py keeps it from reaching anything live.
  tour/tour_mock.cc
  tour/tour_timeline.cc
  tour/tour_screen_state.cc
  tour/tour_keys.cc
  tour/tour_views.cc
  tour/tour_chapters.cc
  tour/tour_demos.cc
  tour/tour_screen.cc
  tour/tour_panels.cc
  tour/tour_window.cc
  # The capture toast: an ImGui window of its own on every system (spec 026
  # T081, R9).
  host_window.cc
  capture_toast.cc
  reading_strip.cc
  reading_strip_window.cc
  watch_frames.cc
  watch_words.cc
  watch_hearing.cc
  watch_hearing_asr.cc
  watch_stability.cc
  watch_tuning.cc
  watch_screenshot.cc
  telemetry.cc
  speech.cc
  speech_system.cc
  familiarity.cc
  translation_source.cc
  translation_worker.cc
  watch_window.cc
  first_run_window.cc
  word_info_window.cc
  dictionary_window.cc
  settings_window.cc
  grammar_window.cc
  update_window.cc
  ${KAIWA_APP_RESOURCES}
  kaiwa_snippet.cc
  card_details.cc
  ui_tasks.cc
  anki_deck_window.cc
  app_update_window.cc
)

add_executable(KAIWA_APP ${CPPSRC})
find_package(ZLIB REQUIRED)
target_link_libraries(KAIWA_APP PRIVATE ZLIB::ZLIB)
target_include_directories(KAIWA_APP PRIVATE ${CMAKE_SOURCE_DIR}/src)
# Hear listens in this process (spec 066): sherpa-onnx's C library sits beside
# the application. Its ONNX Runtime is not copied on Windows: the application's
# own (Microsoft's 1.28.2, the same version) serves it, which the helper's
# contract test passed on.
if(KAIWA_WITH_ASR)
  if(WIN32)
    add_custom_command(TARGET KAIWA_APP POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:sherpa_onnx::c_api>"
              "$<TARGET_FILE_DIR:KAIWA_APP>/")
  else()
    foreach(_lib IN LISTS KAIWA_SHERPA_ONNX_RUNTIME_LIBS)
      add_custom_command(TARGET KAIWA_APP POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_lib}" "$<TARGET_FILE_DIR:KAIWA_APP>/")
    endforeach()
  endif()
endif()
kaiwa_embed_languages(KAIWA_APP
  "${CMAKE_CURRENT_SOURCE_DIR}/app_fonts.cc"
  "${CMAKE_CURRENT_SOURCE_DIR}/release_notes.cc"
  "${CMAKE_CURRENT_SOURCE_DIR}/tour/tour_mock.cc")
# The window icon on Linux; Windows has it from the .rc (spec 026 T029).
kaiwa_embed_icon(KAIWA_APP "${CMAKE_SOURCE_DIR}/installer/kaiwa.ico" kaiwa)
kaiwa_embed_release_notes(KAIWA_APP)
kaiwa_embed_tour_mock(KAIWA_APP)
kaiwa_embed_fonts(KAIWA_APP)
separate_release_and_debug(KAIWA_APP)
# Linux: the .deb for the supported Ubuntu releases (spec 026 T106).
kaiwa_add_deb(TARGET KAIWA_APP ICONS kaiwa OUTPUT_TARGET kaiwa_deb)
kaiwa_add_macos_bundle(TARGET KAIWA_APP OUTPUT_TARGET kaiwa_macos_bundle)
target_include_directories(KAIWA_APP PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(KAIWA_APP SYSTEM PUBLIC imgui glfw/include)
kaiwa_strict_warnings(KAIWA_APP)
kaiwa_windows_manifest(KAIWA_APP)
add_dependencies(KAIWA_APP Fonts)

set_target_properties(KAIWA_APP PROPERTIES OUTPUT_NAME "kaiwa_app")
kaiwa_add_msix(KAIWA_APP)

# Tray application: build for the windowed subsystem so launching it does not
# open a console window behind the tray icon.
if(MSVC)
  # The WINDOWS subsystem expects WinMain; keep the CRT's console entry point
  # so int main() still links.
  target_link_options(KAIWA_APP PRIVATE /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup)
else()
  set_target_properties(KAIWA_APP PROPERTIES WIN32_EXECUTABLE TRUE)
endif()
# ole32 + sapi: the Windows speech synthesiser (spec 022 US5). No new
# dependency ships with this - SAPI5 is part of Windows.
# shcore: GetDpiForMonitor, for the focus tour's caption and practice page
# (spec 023) - sized for the monitor they are on.
if(WIN32)
  target_link_libraries(KAIWA_APP PUBLIC kaiwa_platform kaiwa_imgui glfw opengl32 libcurl Wtsapi32 comctl32
                                         readerwriterqueue ole32 sapi shcore)
else()
  find_package(OpenGL REQUIRED)
  target_link_libraries(KAIWA_APP PUBLIC kaiwa_platform kaiwa_imgui glfw OpenGL::GL libcurl readerwriterqueue
                                         ${CMAKE_DL_LIBS})
endif()

# PaddleOCR: link ONNX Runtime
if(KAIWA_WITH_PADDLEOCR)
  target_link_libraries(KAIWA_APP PUBLIC kaiwa_ocr onnxruntime::onnxruntime)
  target_compile_definitions(KAIWA_APP PRIVATE KAIWA_HAS_PADDLEOCR)
  # Copy the ONNX Runtime library beside the binary: onnxruntime.dll, or on
  # Linux libonnxruntime.so.<major>, found there through $ORIGIN.
  add_custom_command(TARGET KAIWA_APP POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${ONNXRUNTIME_DLL_PATH}"
      "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/${ONNXRUNTIME_RUNTIME_NAME}"
    COMMENT "Copying ${ONNXRUNTIME_RUNTIME_NAME} to bin/")
  kaiwa_copy_onnxruntime_provider(KAIWA_APP)
  if(NOT WIN32)
    set_target_properties(KAIWA_APP PROPERTIES BUILD_RPATH "${KAIWA_RPATH_SELF}" INSTALL_RPATH "${KAIWA_RPATH_SELF}")
  endif()
  add_dependencies(KAIWA_APP PaddleOCRModels)
endif()

target_compile_definitions(KAIWA_APP PRIVATE
  ${KAIWA_TELEMETRY_DEFINITION}
  $<$<CONFIG:Debug>:KAIWA_APP_DEBUG>
  $<$<NOT:$<CONFIG:Debug>>:KAIWA_APP_RELEASE>)

if(MSVC)
  target_compile_options(KAIWA_APP PRIVATE /bigobj)
else()
  target_compile_options(KAIWA_APP PRIVATE
    $<$<CONFIG:Debug>:-ggdb;-Og>
    # -O3, IEEE arithmetic: the reasons are in cmake/ocr_shared.cmake.
    $<$<NOT:$<CONFIG:Debug>>:-O3;-fno-math-errno>)
  if(NOT APPLE) # ld64 has no build ID option; a Mach-O carries LC_UUID (spec 028 T006)
    target_link_options(KAIWA_APP PRIVATE -Wl,--build-id)
  endif()
endif()

# ── KaiwaLens's interface tests (spec 029 T007) ────────────────────────────
# Its screens hosted by imgui_test_engine: the word card, the capture popups
# headless, the reading strip, the update prompt, Settings, the tour, the
# welcome screen, the menu. They rest in Idle between tests
# (ui_tests/ui_tests_main.cc). A host is one call:
# cmake/imgui_test_engine.cmake.
kaiwa_ui_test_host(KAIWA_UI_TESTS
  OUTPUT_NAME kaiwa_ui_tests
  ICON "${CMAKE_SOURCE_DIR}/installer/kaiwa.ico" ICON_NAME kaiwa
  SOURCES
  ui_tests/ui_tests_main.cc
  ocr/raster.cc
  # The word card and what it draws with.
  word_info_window.cc
  word_card_model.cc
  word_relationships.cc
  flashcard_save.cc
  furigana_layout.cc
  kanji_stroke_widget.cc
  kanji_stroke_draw.cc
  card_pitch.cc
  card_body.cc
  kaiwa_snippet.cc
  card_details.cc
  ui_tasks.cc
  jtext/jtext_layout.cc
  jtext/font_tables.cc
  jtext/vertical_orientation.cc
  jtext/vertical_font.cc
  jtext/jtext_widget.cc
  jtext/glyph_alias_loader.cc
  app_fonts.cc
  kaiwa_theme.cc
  # The capture popups as widgets (spec 025 US2), headless here.
  popup_host_window.cc
  ocr_popups.cc
  popup_draw.cc
  popup_interaction.cc
  popup_text.cc
  # The reading strip's drawing half (spec 022).
  reading_strip_window.cc
  watch_frames.cc
  watch_words.cc
  watch_hearing.cc
  watch_hearing_asr.cc
  watch_stability.cc
  watch_tuning.cc
  watch_screenshot.cc
  watch_window.cc
  reading_strip.cc
  familiarity.cc
  translation_source.cc
  # The update prompt, the greeting and the tour (specs 017, 023).
  app_update_window.cc
  welcome_window.cc
  release_notes.cc
  refusals.cc
  watch_lock.cc
  host_window.cc
  capture_toast.cc
  tour_model.cc
  tour_script.cc
  tour/tour_mock.cc
  tour/tour_timeline.cc
  tour/tour_screen_state.cc
  tour/tour_keys.cc
  tour/tour_views.cc
  tour/tour_chapters.cc
  tour/tour_demos.cc
  tour/tour_screen.cc
  tour/tour_panels.cc
  tour/tour_window.cc
  # The interface text, so every screen runs in any language (spec 024).
  lang_table.cc
  ui_text.cc
  # The rest of the screens, so the pseudo-language pass sees every one.
  # KAIWA_HAS_PADDLEOCR is not defined here: Settings compiles without its
  # OCR section, as kaiwa_app does in a build without OCR.
  settings_window.cc
  update_window.cc
  first_run_window.cc
  dictionary_window.cc
  grammar_window.cc
  anki_deck_window.cc
  # Settings lists the bound shortcuts; the listener thread never starts.
  hotkeys.cc
  capture_permission.cc
  # The tray menu and its window form (spec 026 T064).
  tray.cc
  menu_window.cc
  # Lens Mode's annotator against the real dictionaries (spec 068 T015).
  screen_text/annotator.cc
  screen_text/lens_layout.cc
  # Auto Text Tracking itself (spec 067 T064): the real session, its badge
  # and the lens, on a screen the tests give it (Session::startForTests).
  # The core is compiled here, not taken from kaiwa_ocr, which would bring
  # the recogniser and KAIWA_HAS_PADDLEOCR with it; the session's reads go
  # to a stand-in instead of reader.cc (ui_tests_main.cc).
  screen_text/session.cc
  screen_text/badge.cc
  screen_text/lens.cc
  screen_text/tile_grid.cc
  screen_text/text_cache.cc
  screen_text/jobs.cc
  screen_text/session_core.cc
  screen_text/lookup_gesture.cc
  screen_text/moving_areas.cc
)
target_link_libraries(KAIWA_UI_TESTS PRIVATE ZLIB::ZLIB)
target_include_directories(KAIWA_UI_TESTS PRIVATE ${CMAKE_SOURCE_DIR}/src)
kaiwa_embed_tour_mock(KAIWA_UI_TESTS)
