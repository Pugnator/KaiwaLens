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

if(WIN32)
  set(OpenCV_DLL_DIR "C:/Dev/opencv/build/x64/vc16/bin")
endif()

# PaddleOCR native OCR (ONNX Runtime). The sources are no longer listed
# here: they build once into the kaiwa_ocr library, which this app and
# both OCR test binaries link (cmake/ocr_shared.cmake).
if(KAIWA_WITH_PADDLEOCR)
  set(OCR_NATIVE_SOURCES "")
  # Find OpenCV (prefer MSYS2 ucrt64 install).
  #
  # Build against either major (#330). The four contour/geometry entry points
  # this code uses moved into a new `geometry` module in 5, so the component
  # list differs — but they kept their namespace and signatures, so the call
  # sites needed one conditional include and nothing else.
  #
  # 4 is tried FIRST on purpose. It is what we ship and what CI pins, and the
  # OpenCV 5 build is verified to compile and link but not yet to produce
  # identical detection geometry. A box with both installed should keep
  # building what it ships until that comparison has been run.
  # An explicitly-set OpenCV_DIR wins, whichever major it names — otherwise
  # asking for 4 first would quietly ignore it and use the system 4 instead,
  # which is worse than either default.
  # The vendored build (KAIWA_VENDOR_OPENCV) is set up once in the root
  # list file and its targets are already in this scope, so re-running
  # find_package here would silently prefer the prefix copy over the one
  # we just built - which is exactly what happened the first time.
  if(KAIWA_VENDOR_OPENCV AND OpenCV_LIBS)
    set(OpenCV_FOUND TRUE)
  endif()
  if(NOT OpenCV_FOUND AND OpenCV_DIR)
    find_package(OpenCV QUIET COMPONENTS core imgproc imgcodecs)
  endif()
  if(NOT OpenCV_FOUND)
    find_package(OpenCV 4 QUIET COMPONENTS core imgproc imgcodecs)
  endif()
  if(NOT OpenCV_FOUND)
    find_package(OpenCV 5 QUIET COMPONENTS core imgproc imgcodecs geometry)
  endif()
  # Whatever route got us to 5, the geometry module has to be linked.
  if(OpenCV_FOUND AND NOT KAIWA_VENDOR_OPENCV AND OpenCV_VERSION_MAJOR GREATER_EQUAL 5)
    find_package(OpenCV REQUIRED COMPONENTS core imgproc imgcodecs geometry)
  endif()
  if(NOT OpenCV_FOUND AND WIN32)
    set(OpenCV_DIR "C:/msys64/ucrt64/lib/cmake/opencv4" CACHE PATH "OpenCV CMake config directory")
    find_package(OpenCV 4 QUIET COMPONENTS core imgproc imgcodecs)
  endif()
  if(NOT OpenCV_FOUND)
    # Fatal when OCR was required rather than merely preferred (#294).
    #
    # This branch is why a release could ship OCR models next to an app that
    # cannot OCR. The model download runs from the root list file, long before
    # this directory is added, so it is unaffected — and the `set(... OFF)`
    # below is directory-scoped, so the root never learns OCR was dropped
    # either. The release then packaged det.onnx/rec.onnx, checked they were
    # present, and called that proof: the guard asserted on the artifact that
    # is always there and never on the capability. Fail at configure time,
    # where the cause is still legible.
    set(KAIWA_OCR_MISSING_OPENCV
      "OpenCV 4 not found (found version: '${OpenCV_VERSION}').\n"
      "Install via: pacman -S mingw-w64-ucrt-x86_64-opencv\n"
      "Or set OpenCV_DIR to your OpenCV 4 CMake config directory.\n"
      "OpenCV 5 is not yet supported (#307).\n")
    if(KAIWA_REQUIRE_OCR)
      message(FATAL_ERROR
        ${KAIWA_OCR_MISSING_OPENCV}
        "KAIWA_REQUIRE_OCR is ON, so refusing to build an app without OCR.")
    endif()
    message(WARNING ${KAIWA_OCR_MISSING_OPENCV} "OCR will be built out.")
    set(OCR_NATIVE_SOURCES "")
    set(KAIWA_WITH_PADDLEOCR OFF)
  else()
    message(STATUS "OpenCV found: ${OpenCV_VERSION} at ${OpenCV_DIR}")
    # OpenCV is settled, so the OCR layer can be built - once, here.
    if(NOT TARGET kaiwa_ocr)
      include(${CMAKE_SOURCE_DIR}/cmake/ocr_shared.cmake)
    endif()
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
  welcome_window.cc
  # Spec 023: the focus tour. tour_model and tour_layout decide and carry no
  # window, so tests/cpp/ui compiles them directly; the rest draws.
  tour_model.cc
  tour_layout.cc
  tour_script.cc
  tour_anchors.cc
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
  tour/tour_window.cc
  # The tour's dim and caption, the practice page and the capture toast:
  # ImGui windows of their own on every system (spec 026 T079-T081, R9).
  host_window.cc
  focus_layer.cc
  practice_page.cc
  capture_toast.cc
  focus_tour.cc
  reading_strip.cc
  reading_strip_window.cc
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
  anki_deck_window.cc
  app_update_window.cc
)

add_executable(KAIWA_APP ${CPPSRC})
kaiwa_embed_languages(KAIWA_APP)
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
target_include_directories(KAIWA_APP SYSTEM PUBLIC imgui glfw/include ${OpenCV_INCLUDE_DIRS})
kaiwa_strict_warnings(KAIWA_APP)
kaiwa_windows_manifest(KAIWA_APP)
add_dependencies(KAIWA_APP Fonts)

set_target_properties(KAIWA_APP PROPERTIES OUTPUT_NAME "kaiwa_app")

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

# PaddleOCR: link ONNX Runtime + OpenCV
if(KAIWA_WITH_PADDLEOCR)
  target_link_libraries(KAIWA_APP PUBLIC kaiwa_ocr onnxruntime::onnxruntime ${OpenCV_LIBS})
  target_compile_definitions(KAIWA_APP PRIVATE KAIWA_HAS_PADDLEOCR)
  target_include_directories(KAIWA_APP SYSTEM PRIVATE ${OpenCV_INCLUDE_DIRS})
  # Copy the ONNX Runtime library beside the binary: onnxruntime.dll, or on
  # Linux libonnxruntime.so.<version>, found there through $ORIGIN.
  add_custom_command(TARGET KAIWA_APP POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${ONNXRUNTIME_DLL_PATH}"
      "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/${ONNXRUNTIME_RUNTIME_NAME}"
    COMMENT "Copying ${ONNXRUNTIME_RUNTIME_NAME} to bin/")
  if(NOT WIN32)
    set_target_properties(KAIWA_APP PROPERTIES BUILD_RPATH "${KAIWA_RPATH_SELF}" INSTALL_RPATH "${KAIWA_RPATH_SELF}")
  endif()
  add_dependencies(KAIWA_APP PaddleOCRModels)
endif()

target_compile_definitions(KAIWA_APP PRIVATE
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
  reading_strip.cc
  familiarity.cc
  translation_source.cc
  # The update prompt, the greeting and the tour (specs 017, 023).
  app_update_window.cc
  welcome_window.cc
  release_notes.cc
  focus_tour.cc
  host_window.cc
  capture_toast.cc
  focus_layer.cc
  practice_page.cc
  tour_anchors.cc
  tour_model.cc
  tour_layout.cc
  tour_script.cc
  tour/tour_mock.cc
  tour/tour_timeline.cc
  tour/tour_screen_state.cc
  tour/tour_keys.cc
  tour/tour_views.cc
  tour/tour_chapters.cc
  tour/tour_demos.cc
  tour/tour_screen.cc
  tour/tour_window.cc
  # The interface text, so every screen runs in any language (spec 024).
  lang_table.cc
  ui_text.cc
  # The rest of the screens, so the pseudo-language pass sees every one.
  # KAIWA_HAS_PADDLEOCR is not defined here: Settings compiles without its
  # OCR section, as kaiwa_app does in a build without OpenCV.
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
)
kaiwa_embed_tour_mock(KAIWA_UI_TESTS)
