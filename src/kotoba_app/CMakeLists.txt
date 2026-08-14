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
  ${KAIWA_APP_DIR}/imgui/imgui.cpp
  ${KAIWA_APP_DIR}/imgui/imgui_demo.cpp
  ${KAIWA_APP_DIR}/imgui/imgui_draw.cpp
  ${KAIWA_APP_DIR}/imgui/imgui_tables.cpp
  ${KAIWA_APP_DIR}/imgui/imgui_widgets.cpp
  ${KAIWA_APP_DIR}/imgui/misc/cpp/imgui_stdlib.cpp
  ${KAIWA_APP_DIR}/imgui/backends/imgui_impl_glfw.cpp
  ${KAIWA_APP_DIR}/imgui/backends/imgui_impl_opengl3.cpp
  ${KAIWA_APP_DIR}/glad/glad.c
)

add_executable(KOTOBA_APP
  ${IMGUI}
  main.cc
  # Shared with kaiwa_app, compiled as-is: the game window is a pure view
  # over the engine, and these four have no OCR dependencies.
  ${KAIWA_APP_DIR}/kotoba_battle_window.cc
  ${KAIWA_APP_DIR}/kanji_stroke_widget.cc
  ${KAIWA_APP_DIR}/kaiwa_snippet.cc
  ${KAIWA_APP_DIR}/update_window.cc
  kotoba_app.rc
)
separate_release_and_debug(KOTOBA_APP)

target_include_directories(KOTOBA_APP PUBLIC
  ${KAIWA_APP_DIR}/imgui
  ${KAIWA_APP_DIR}/glfw/include
  ${KAIWA_APP_DIR}/readerwriterqueue
  ${KAIWA_APP_DIR}
  ${CMAKE_CURRENT_SOURCE_DIR}
)
add_dependencies(KOTOBA_APP Fonts)

set_target_properties(KOTOBA_APP PROPERTIES OUTPUT_NAME "kotoba_app")

# Windowed subsystem: a game should not open a console behind itself.
if(MSVC)
  target_link_options(KOTOBA_APP PRIVATE /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup)
else()
  set_target_properties(KOTOBA_APP PROPERTIES WIN32_EXECUTABLE TRUE)
endif()

target_link_libraries(KOTOBA_APP PUBLIC glfw opengl32)

target_compile_definitions(KOTOBA_APP PRIVATE
  $<$<CONFIG:Debug>:KAIWA_APP_DEBUG>
  $<$<NOT:$<CONFIG:Debug>>:KAIWA_APP_RELEASE>)

if(MSVC)
  target_compile_options(KOTOBA_APP PRIVATE /bigobj)
else()
  target_compile_options(KOTOBA_APP PRIVATE
    $<$<CONFIG:Debug>:-ggdb;-Og>
    $<$<NOT:$<CONFIG:Debug>>:-Ofast>)
  target_link_options(KOTOBA_APP PRIVATE -Wl,--build-id)
endif()
