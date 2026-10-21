# ─── The OCR engine, compiled once ───────────────────────────────────────
#
# src/kaiwa_app/ocr is the ONNX Runtime inference layer, and it
# was built three times: into the app, into ocr_smoke_tests, and into
# ocr_unit_tests. Measured from ninja's own log, 201.6s of compilation of
# which 104.3s was the same files compiled again:
#
#   paddleocr_engine 24.7s   postprocess 23.5s   ocr_engine_factory 12.8s
#   path_utils 12.3s         http_ocr_engine 11.5s   image_utils 11.4s
#   preprocess 8.1s
#
# Unlike the imgui app layer, this one shares cleanly. Nothing under ocr/
# includes imgui, so there is no test-engine variant to reconcile, and the
# two test-only macros (PPOCR_MODEL_DIR, OCR_TEST_DATA_DIR) are read only
# by the test sources themselves - never by the engine. The three targets
# were compiling byte-for-byte equivalent objects.
#
# It needs ONNX Runtime and nothing else: no OpenCV since 2026-10-07 (spec
# 019) - the images, the geometry and the pixel operations are its own.

set(_ocr_dir "${CMAKE_SOURCE_DIR}/src/kaiwa_app/ocr")

add_library(kaiwa_ocr STATIC
  "${_ocr_dir}/paddleocr_engine.cc"
  "${_ocr_dir}/preprocess.cc"
  "${_ocr_dir}/postprocess.cc"
  # Spec 019: the contour geometry and the pixel operations the
  # post-processing is built on, which replaced OpenCV.
  "${_ocr_dir}/geometry.cc"
  "${_ocr_dir}/raster.cc"
  "${_ocr_dir}/image_utils.cc"
  "${_ocr_dir}/path_utils.cc"
  "${_ocr_dir}/ocr_engine_factory.cc"
  "${_ocr_dir}/ocr_manager.cc"
  # Spec 067: the screen text cache's core: change tracking, the line store
  # and the job queue. No OS and no window, so the tests link it here.
  "${CMAKE_SOURCE_DIR}/src/kaiwa_app/screen_text/tile_grid.cc"
  "${CMAKE_SOURCE_DIR}/src/kaiwa_app/screen_text/text_cache.cc"
  "${CMAKE_SOURCE_DIR}/src/kaiwa_app/screen_text/jobs.cc"
  "${CMAKE_SOURCE_DIR}/src/kaiwa_app/screen_text/session_core.cc"
  "${CMAKE_SOURCE_DIR}/src/kaiwa_app/screen_text/lookup_gesture.cc"
  "${CMAKE_SOURCE_DIR}/src/kaiwa_app/screen_text/moving_areas.cc"
  # Spec 068: where Lens Mode's marks go, renderer-free.
  "${CMAKE_SOURCE_DIR}/src/kaiwa_app/screen_text/lens_layout.cc"
)

target_include_directories(kaiwa_ocr PUBLIC
  "${CMAKE_SOURCE_DIR}/src/kaiwa_app"
  "${CMAKE_SOURCE_DIR}/src/kaiwa_core/include"
)
target_include_directories(kaiwa_ocr SYSTEM PUBLIC
  "${CMAKE_SOURCE_DIR}/externals/logger"
  "${CMAKE_SOURCE_DIR}/externals"
  "${CMAKE_SOURCE_DIR}/externals/curl/include"
)
kaiwa_strict_warnings(kaiwa_ocr)

# PUBLIC because consumers compile this layer's headers behind the same
# macro; all three of them defined it separately before.
target_compile_definitions(kaiwa_ocr PUBLIC KAIWA_HAS_PADDLEOCR)

# A capture arrives as the platform's Image (spec 026 T015): the header-only
# type, from the platform's portable half.
target_link_libraries(kaiwa_ocr PUBLIC kaiwa_platform_core)

target_link_libraries(kaiwa_ocr PUBLIC
  KAIWA_CORE tinyLog
  onnxruntime::onnxruntime
  libcurl
)

# The app compiled this layer at -Ofast and the tests compiled it at the
# project default, so tst_e2e_latency was not timing the code we ship.
# One library, one answer, and it is the app's - that is what runs on a
# user's machine.
#
# -O3 with IEEE arithmetic, not -Ofast, since 2026-09-28: fast-math let
# the compiler assume no NaN or infinity reaches the geometry and reorder
# float sums, while the UI host and cpp_tests built the same code without
# it. Measured with kaiwa_bench (Linux, three 10-iteration runs each): the
# CER is identical on every case, and OCR is 3.4% slower in all (-1% to
# +7% per case). -fno-math-errno is the one part of fast-math that keeps
# IEEE results; it only stops <cmath> setting errno.
if(NOT MSVC)
  target_compile_options(kaiwa_ocr PRIVATE
    $<$<CONFIG:Debug>:-ggdb;-Og>
    $<$<NOT:$<CONFIG:Debug>>:-O3;-fno-math-errno>)
endif()

set_target_properties(kaiwa_ocr PROPERTIES
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
  POSITION_INDEPENDENT_CODE ON)
