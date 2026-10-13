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

add_executable(kaiwa_asr main.cc model_config.cc recognizer.cc lines.cc)
target_include_directories(kaiwa_asr PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../../externals/picosha2)
target_link_libraries(kaiwa_asr PRIVATE sherpa_onnx::c_api nlohmann_json::nlohmann_json)
if(NOT MSVC)
  target_compile_options(kaiwa_asr PRIVATE -Wall -Wextra)
endif()

# The libraries sit beside the helper, found through its own directory.
if(APPLE)
  set_target_properties(kaiwa_asr PROPERTIES BUILD_RPATH "@loader_path" INSTALL_RPATH "@loader_path")
elseif(UNIX)
  set_target_properties(kaiwa_asr PROPERTIES BUILD_RPATH "$ORIGIN" INSTALL_RPATH "$ORIGIN")
endif()
set_target_properties(kaiwa_asr PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
foreach(_lib IN LISTS KAIWA_SHERPA_ONNX_RUNTIME_LIBS)
  add_custom_command(TARGET kaiwa_asr POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_lib}" "${CMAKE_BINARY_DIR}/bin/")
endforeach()
