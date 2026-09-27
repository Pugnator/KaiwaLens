# ─── Dear ImGui, compiled once ───────────────────────────────────────────
#
# kaiwa_app and kotoba_app are two shells over the same UI code, and each
# was compiling the whole of Dear ImGui for itself. Measured from ninja's
# own log: imgui.cpp 26s, imgui_widgets 17s, imgui_draw 13s, imgui_demo
# 12s - paid twice, every clean build.
#
# imgui_demo.cpp is deliberately absent: the apps never call
# ShowDemoWindow, and the only caller of anything in that file is
# imgui_test_engine's metrics window - which builds its own imgui anyway
# (below), because the engine's hooks must be compiled INTO imgui with
# IMGUI_ENABLE_TEST_ENGINE. That target cannot share this library and is
# not meant to.
#
# glad is here too: it is the GL loader both shells link, and it was
# likewise compiled twice.

set(_imgui_dir "${CMAKE_SOURCE_DIR}/src/kaiwa_app/imgui")

add_library(kaiwa_imgui STATIC
  "${_imgui_dir}/imgui.cpp"
  "${_imgui_dir}/imgui_draw.cpp"
  "${_imgui_dir}/imgui_tables.cpp"
  "${_imgui_dir}/imgui_widgets.cpp"
  "${_imgui_dir}/misc/cpp/imgui_stdlib.cpp"
  # FreeType as the font loader (IMGUI_ENABLE_FREETYPE, top-level CMakeLists).
  "${_imgui_dir}/misc/freetype/imgui_freetype.cpp"
  "${_imgui_dir}/backends/imgui_impl_glfw.cpp"
  "${_imgui_dir}/backends/imgui_impl_opengl3.cpp"
  "${CMAKE_SOURCE_DIR}/src/kaiwa_app/glad/glad.c"
)

# Upstream's directories are SYSTEM, so their headers are not held to
# our warnings (strict_warnings.cmake). src/kaiwa_app is ours and is not.
target_include_directories(kaiwa_imgui SYSTEM PUBLIC
  "${_imgui_dir}"
  "${CMAKE_SOURCE_DIR}/src/kaiwa_app/glfw/include"
)
target_include_directories(kaiwa_imgui PUBLIC "${CMAKE_SOURCE_DIR}/src/kaiwa_app")

# The backends include GLFW headers; the target is defined by the app's
# add_subdirectory(glfw), which runs before this is used.
if(TARGET glfw)
  target_link_libraries(kaiwa_imgui PUBLIC glfw)
endif()
# Static, from externals/freetype (top-level CMakeLists).
target_link_libraries(kaiwa_imgui PUBLIC freetype)

set_target_properties(kaiwa_imgui PROPERTIES POSITION_INDEPENDENT_CODE ON)
