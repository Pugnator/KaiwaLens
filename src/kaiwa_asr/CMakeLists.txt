cmake_minimum_required(VERSION 3.21)

# kaiwa_asr: the speech helper (spec 065). It knows nothing of KaiwaLens:
# audio in, JSON lines out (specs/065-speech-subtitles/contracts/kaiwa-asr.md).
# It links sherpa-onnx and the ONNX Runtime that comes with it, never the
# application's. Built from the top level under KAIWA_WITH_ASR, or alone:
#
#   cmake -S src/kaiwa_asr -B build-asr -G Ninja -DCMAKE_BUILD_TYPE=Release \
#         -DCMAKE_PREFIX_PATH=/opt/homebrew
#   cmake --build build-asr

project(KAIWA_ASR LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT TARGET sherpa_onnx::c_api)
  include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/sherpa_onnx.cmake)
endif()
find_package(nlohmann_json REQUIRED)

# The recognizer, as a library: the application links it and hears in its own
# process (spec 066; since 2026-10-14 its ONNX Runtime is the sherpa-onnx
# library's own file name's twin, Microsoft's 1.28.2, so both can live in one
# process); the helper program below is for the bench and the contract test.
add_library(kaiwa_asr_core STATIC model_config.cc recognizer.cc)
target_include_directories(kaiwa_asr_core
  PUBLIC ${CMAKE_CURRENT_LIST_DIR}/..
  PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../../externals/picosha2)
target_link_libraries(kaiwa_asr_core PUBLIC sherpa_onnx::c_api nlohmann_json::nlohmann_json)
target_compile_features(kaiwa_asr_core PUBLIC cxx_std_20)
if(NOT MSVC)
  target_compile_options(kaiwa_asr_core PRIVATE -Wall -Wextra)
endif()

add_executable(kaiwa_asr main.cc lines.cc)
target_link_libraries(kaiwa_asr PRIVATE kaiwa_asr_core nlohmann_json::nlohmann_json)
if(NOT MSVC)
  target_compile_options(kaiwa_asr PRIVATE -Wall -Wextra)
endif()
# The application's manifest, for its activeCodePage UTF-8: model paths reach
# sherpa-onnx as narrow strings, and without it they are in the system's code
# page, where a user folder in Japanese (or, on a non-Russian system,
# Cyrillic) cannot be written and the model is not found. Measured on a
# machine with the system-wide UTF-8 option on, where the path worked
# anyway; this makes it hold on every Windows 10 1903 or later (spec 065 W2).
if(MSVC)
  target_sources(kaiwa_asr PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../../cmake/windows/kaiwa.manifest)
endif()

# The libraries sit beside the helper, found through its own directory.
if(APPLE)
  set_target_properties(kaiwa_asr PROPERTIES BUILD_RPATH "@loader_path" INSTALL_RPATH "@loader_path")
elseif(UNIX)
  set_target_properties(kaiwa_asr PROPERTIES BUILD_RPATH "$ORIGIN" INSTALL_RPATH "$ORIGIN")
endif()
# On Windows the helper has a folder of its own, bin/asr: its onnxruntime.dll
# (1.28.2, sherpa-onnx's) and the application's (1.17.3, for OCR) have the
# same name, and Windows loads a program's DLLs from its own folder first.
# Beside each other, whichever was copied last would serve both, and the
# other would fail to start or to load its model (found on the first Windows
# build, spec 065 W2). On macOS and Linux the libraries are found by rpath.
if(WIN32)
  set(_asr_bin "${CMAKE_BINARY_DIR}/bin/asr")
else()
  set(_asr_bin "${CMAKE_BINARY_DIR}/bin")
endif()
set_target_properties(kaiwa_asr PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${_asr_bin}")
foreach(_lib IN LISTS KAIWA_SHERPA_ONNX_RUNTIME_LIBS)
  add_custom_command(TARGET kaiwa_asr POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_lib}" "${_asr_bin}/")
endforeach()

# The pins of each model, beside where its files are fetched to: the application
# reads the sources, sizes and checksums from them (spec 066). The files
# themselves are never bundled (spec 065 FR-018).
# Only the model Hear uses: the others are for the bench (spec 065).
set(_asr_shipped_models reazonspeech-k2-v2)
# With DirectML, its GPU form too: the same model with the encoder in full
# precision, which DirectML runs about twice as fast as the CPU runs the int8
# one (the int8 encoder is slower there than on the CPU; docs/asr_design_decisions.md).
if(WIN32 AND KAIWA_WITH_DIRECTML)
  list(APPEND _asr_shipped_models reazonspeech-k2-v2-gpu)
endif()
foreach(_model_name IN LISTS _asr_shipped_models)
  set(_pins "${CMAKE_CURRENT_LIST_DIR}/models/${_model_name}/model.json")
  add_custom_command(TARGET kaiwa_asr POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_pins}"
            "${CMAKE_BINARY_DIR}/bin/models/asr/${_model_name}/model.json")
endforeach()
