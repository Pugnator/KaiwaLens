# An interface-test host: an executable with Dear ImGui compiled WITH the
# test engine's hooks, the test engine itself, and the application sources
# it hosts (#376; spec 029 T002).
#
# kaiwa_ui_tests (KaiwaLens's screens) is its host. It cannot use the shared
# kaiwa_imgui library: the engine's hooks are compiled into imgui itself via
# IMGUI_ENABLE_TEST_ENGINE, so the host needs its own copy with a different
# macro set. imgui_demo.cpp is here
# and not in the shared library because ShowMetricsWindow lives in it and
# imgui_te_ui.cpp calls it.
#
# License: Dear ImGui Test Engine License (free under $2M turnover) -
# src/kaiwa_app/imgui_test_engine/LICENSE.txt, noted for #292.
#
#   kaiwa_ui_test_host(<target>
#     OUTPUT_NAME <binary name>
#     ICON <path to .ico> ICON_NAME <resource name>
#     SOURCES <the host's main and the application sources it hosts>...)

function(kaiwa_ui_test_host target)
  cmake_parse_arguments(ARG "" "OUTPUT_NAME;ICON;ICON_NAME" "SOURCES" ${ARGN})
  set(app "${CMAKE_SOURCE_DIR}/src/kaiwa_app")

  set(engine
    ${app}/imgui_test_engine/imgui_te_engine.cpp
    ${app}/imgui_test_engine/imgui_te_context.cpp
    ${app}/imgui_test_engine/imgui_te_coroutine.cpp
    ${app}/imgui_test_engine/imgui_te_exporters.cpp
    ${app}/imgui_test_engine/imgui_te_perftool.cpp
    ${app}/imgui_test_engine/imgui_te_ui.cpp
    ${app}/imgui_test_engine/imgui_te_utils.cpp
    ${app}/imgui_test_engine/imgui_capture_tool.cpp)
  set(imgui
    ${app}/imgui/imgui.cpp
    ${app}/imgui/imgui_demo.cpp
    ${app}/imgui/imgui_draw.cpp
    ${app}/imgui/imgui_tables.cpp
    ${app}/imgui/imgui_widgets.cpp
    ${app}/imgui/misc/cpp/imgui_stdlib.cpp
    ${app}/imgui/misc/freetype/imgui_freetype.cpp
    ${app}/imgui/backends/imgui_impl_glfw.cpp
    ${app}/imgui/backends/imgui_impl_opengl3.cpp
    ${app}/glad/glad.c)

  add_executable(${target} ${imgui} ${engine} ${ARG_SOURCES})
  kaiwa_embed_languages(${target}
    "${app}/app_fonts.cc" "${app}/release_notes.cc" "${app}/tour/tour_mock.cc")
  kaiwa_embed_icon(${target} "${ARG_ICON}" ${ARG_ICON_NAME})
  kaiwa_embed_release_notes(${target})
  kaiwa_embed_fonts(${target})

  target_include_directories(${target} PUBLIC
    ${app}
    ${CMAKE_SOURCE_DIR}/src/kaiwa_core/include
    ${CMAKE_SOURCE_DIR}/src/kaiwa_core/include/dicts
    ${CMAKE_SOURCE_DIR}/src/kaiwa_core/cpp
    ${CMAKE_SOURCE_DIR}/src/kaiwa_core/src)
  target_include_directories(${target} SYSTEM PUBLIC
    ${app}/imgui
    ${app}/imgui_test_engine
    ${app}/glfw/include
    ${app}/readerwriterqueue
    ${LUA_INCLUDE_DIR}
    ${CMAKE_SOURCE_DIR}/externals/logger
    ${CMAKE_SOURCE_DIR}/externals/yaml-cpp/include)
  # Its own imgui and the test engine are upstream code compiled in here.
  kaiwa_strict_warnings(${target} VENDORED_SOURCES ${imgui} ${engine})
  kaiwa_windows_manifest(${target})
  add_dependencies(${target} Fonts KAIWA_CORE)
  set_target_properties(${target} PROPERTIES OUTPUT_NAME "${ARG_OUTPUT_NAME}")

  # Console subsystem on purpose: the results ARE the output.
  # comctl32: the popup host's hit-test subclass (SetWindowSubclass).
  if(WIN32)
    target_link_libraries(${target} PUBLIC kaiwa_platform glfw opengl32 shcore comctl32 freetype)
  else()
    find_package(OpenGL REQUIRED)
    target_link_libraries(${target} PUBLIC kaiwa_platform glfw OpenGL::GL freetype ${CMAKE_DL_LIBS})
  endif()
  target_link_libraries(${target} PUBLIC KaiwaVersion KAIWA_CORE tinyLog nlohmann_json::nlohmann_json)

  target_compile_definitions(${target} PRIVATE
    IMGUI_ENABLE_TEST_ENGINE
    IMGUI_TEST_ENGINE_ENABLE_COROUTINE_STDTHREAD_IMPL=1
    # Off: a failing test's frame is taken by the host itself, the frame
    # after the failing check (spec 032 US2), not by the engine at the
    # test's end, when the test has already put the screen back.
    IMGUI_TEST_ENGINE_ENABLE_CAPTURE=0
    # Compiles appUpdateSetStateForTests, which reaches the update UI's
    # states without a network call. Not defined for any shipping target.
    KAIWA_UI_TESTS
    # Spec 025 T031: the vertical-form judgement the kaiwa_jtext tests read.
    KAIWA_JTEXT_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data/jtext"
    $<$<CONFIG:Debug>:KAIWA_APP_DEBUG>
    $<$<NOT:$<CONFIG:Debug>>:KAIWA_APP_RELEASE>)

  if(NOT MSVC)
    target_compile_options(${target} PRIVATE
      $<$<CONFIG:Debug>:-ggdb;-Og>
      # -O3, IEEE arithmetic: the reasons are in cmake/ocr_shared.cmake.
      $<$<NOT:$<CONFIG:Debug>>:-O3;-fno-math-errno>)
    if(NOT APPLE) # ld64 has no build ID option (spec 028 T006)
      target_link_options(${target} PRIVATE -Wl,--build-id)
    endif()
  endif()
endfunction()
