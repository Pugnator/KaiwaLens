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
  # fallback merged, ink-less characters drawn as nothing (app_fonts.hh).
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
# How a host is built is cmake/imgui_test_engine.cmake (spec 029 T002).
kaiwa_ui_test_host(KOTOBA_UI_TESTS
  OUTPUT_NAME kotoba_ui_tests
  ICON "${CMAKE_CURRENT_SOURCE_DIR}/kotoba.ico" ICON_NAME kotoba
  SOURCES
  ui_tests_main.cc
  # What the game shell compiles (KOTOBA_APP above), and nothing of
  # KaiwaLens's screens: those are kaiwa_ui_tests' (spec 029 T008).
  ${KAIWA_APP_DIR}/kotoba_battle_window.cc
  ${KAIWA_APP_DIR}/learn_screen.cc
  ${KAIWA_APP_DIR}/kanji_stroke_widget.cc
  ${KAIWA_APP_DIR}/kaiwa_snippet.cc
  ${KAIWA_APP_DIR}/popup_text.cc
  ${KAIWA_APP_DIR}/update_window.cc
  ${KAIWA_APP_DIR}/kaiwa_theme.cc
  ${KAIWA_APP_DIR}/lang_table.cc
  ${KAIWA_APP_DIR}/ui_text.cc
  ${KAIWA_APP_DIR}/app_fonts.cc
  ${KAIWA_APP_DIR}/jtext/glyph_alias_loader.cc
)
target_include_directories(KOTOBA_UI_TESTS PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

if(MSVC)
  target_compile_options(KOTOBA_APP PRIVATE /bigobj)
else()
  target_compile_options(KOTOBA_APP PRIVATE
    $<$<CONFIG:Debug>:-ggdb;-Og>
    # -O3, IEEE arithmetic: the reasons are in cmake/ocr_shared.cmake.
    $<$<NOT:$<CONFIG:Debug>>:-O3;-fno-math-errno>)
  target_link_options(KOTOBA_APP PRIVATE -Wl,--build-id)
endif()
