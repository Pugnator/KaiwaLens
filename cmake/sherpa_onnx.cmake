# cmake/sherpa_onnx.cmake
#
# sherpa-onnx's shared C API for Hear's recognizer (specs 065, 066).
#
# Windows with KAIWA_WITH_DIRECTML: built from source on the application's
# own ONNX Runtime (the DirectML one, cmake/onnxruntime.cmake) by
# tools/build_sherpa_onnx_windows.ps1, so Hear can decode on the GPU; the
# prebuilt archive is compiled without DirectML. The build is kept in
# %LOCALAPPDATA%\kaiwa-sherpa for other build trees. kaiwa_asr's folder gets
# the application's runtime beside it.
#
# Elsewhere: the prebuilt archive. It carries its own build of ONNX Runtime
# 1.28.2. The application's OCR is on 1.28.2 too, Microsoft's build, a
# different file of the same name. One process holds one of them: on Windows
# the application links this C API and runs it on its own onnxruntime.dll
# (the helper's contract test and tests/cpp/asr/tst_inprocess.cc pass that
# way), so sherpa's runtime is not copied beside the application. The bench's
# program kaiwa_asr keeps sherpa's own, in a folder of its own.
#
# Included only under KAIWA_WITH_ASR, after cmake/onnxruntime.cmake. Defines
# the imported target sherpa_onnx::c_api and KAIWA_SHERPA_ONNX_RUNTIME_LIBS,
# the shared libraries that sit beside a program using it.
#
# The archive is pinned by SHA-256 per platform; a platform without a pin
# stops the configure rather than download something unchecked.

set(KAIWA_SHERPA_ONNX_VERSION "1.13.8")
set(_sherpa_release "https://github.com/k2-fsa/sherpa-onnx/releases/download/v${KAIWA_SHERPA_ONNX_VERSION}")
set(_sherpa_dir "${CMAKE_BINARY_DIR}/sherpa-onnx")

if(WIN32 AND KAIWA_WITH_DIRECTML)
  # Named by the patch's hash, as the script names its build: a changed patch
  # is built and staged again.
  set(_sherpa_patch "${CMAKE_SOURCE_DIR}/tools/patches/sherpa-onnx-${KAIWA_SHERPA_ONNX_VERSION}-directml.patch")
  file(SHA256 "${_sherpa_patch}" _sherpa_patch_hash)
  string(SUBSTRING "${_sherpa_patch_hash}" 0 8 _sherpa_patch_hash)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_sherpa_patch}")
  set(_sherpa_root "${_sherpa_dir}/sherpa-onnx-v${KAIWA_SHERPA_ONNX_VERSION}-win-x64-dml-${_sherpa_patch_hash}")
  if(NOT EXISTS "${_sherpa_root}/lib/sherpa-onnx-c-api.dll")
    message(STATUS "Staging sherpa-onnx ${KAIWA_SHERPA_ONNX_VERSION} on the DirectML runtime; built from source the first time ...")
    execute_process(
      COMMAND powershell -NoProfile -ExecutionPolicy Bypass
              -File "${CMAKE_SOURCE_DIR}/tools/build_sherpa_onnx_windows.ps1"
              "${KAIWA_SHERPA_ONNX_VERSION}" "${ONNXRUNTIME_DIR}" "${_sherpa_root}"
      RESULT_VARIABLE _sherpa_build_rc)
    if(NOT _sherpa_build_rc EQUAL 0)
      message(FATAL_ERROR "Building sherpa-onnx from source failed (rc=${_sherpa_build_rc})")
    endif()
  endif()
  set(KAIWA_SHERPA_ONNX_RUNTIME_LIBS
      "${_sherpa_root}/lib/sherpa-onnx-c-api.dll"
      "${ONNXRUNTIME_DIR}/lib/onnxruntime.dll"
      "${ONNXRUNTIME_DIR}/lib/onnxruntime_providers_shared.dll"
      "${ONNXRUNTIME_DIR}/lib/DirectML.dll")
else()
  if(APPLE)
    set(_sherpa_name "sherpa-onnx-v${KAIWA_SHERPA_ONNX_VERSION}-osx-universal2-shared")
    set(_sherpa_sha256 "2249f97f10df7d828af1b0d10e3d1eeaa2198b60b9a999a7ed853c150181ccfd")
    set(_sherpa_runtime libsherpa-onnx-c-api.dylib libonnxruntime.dylib)
  elseif(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(_sherpa_name "sherpa-onnx-v${KAIWA_SHERPA_ONNX_VERSION}-win-x64-shared-MD-Release")
    set(_sherpa_sha256 "3e971a04b2e0ba4dfa53d381a006367ce8c9f5f09b4ae00043e9845c2baded22")
    set(_sherpa_runtime sherpa-onnx-c-api.dll onnxruntime.dll onnxruntime_providers_shared.dll)
  elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64)$")
    set(_sherpa_name "sherpa-onnx-v${KAIWA_SHERPA_ONNX_VERSION}-linux-x64-shared")
    set(_sherpa_sha256 "c0bdb7907d3a74bba1d55d22bf4d9fa75586cf1530614ebe88a27b9118e015c4")
    set(_sherpa_runtime libsherpa-onnx-c-api.so libonnxruntime.so)
  else()
    message(FATAL_ERROR "KAIWA_WITH_ASR: no pinned sherpa-onnx archive for ${CMAKE_SYSTEM_NAME} ${CMAKE_SYSTEM_PROCESSOR}")
  endif()

  set(_sherpa_archive "${_sherpa_dir}/${_sherpa_name}.tar.bz2")
  set(_sherpa_root "${_sherpa_dir}/${_sherpa_name}")

  if(NOT EXISTS "${_sherpa_root}/include/sherpa-onnx/c-api/c-api.h")
    file(MAKE_DIRECTORY "${_sherpa_dir}")
    if(NOT EXISTS "${_sherpa_archive}")
      message(STATUS "Downloading ${_sherpa_name} ...")
      file(DOWNLOAD "${_sherpa_release}/${_sherpa_name}.tar.bz2" "${_sherpa_archive}"
           EXPECTED_HASH SHA256=${_sherpa_sha256} SHOW_PROGRESS TIMEOUT 600 INACTIVITY_TIMEOUT 60)
    endif()
    file(SHA256 "${_sherpa_archive}" _sherpa_got)
    if(NOT _sherpa_got STREQUAL "${_sherpa_sha256}")
      file(REMOVE "${_sherpa_archive}")
      message(FATAL_ERROR "sherpa-onnx archive differs from its pin (${_sherpa_got}); discarded")
    endif()
    file(ARCHIVE_EXTRACT INPUT "${_sherpa_archive}" DESTINATION "${_sherpa_dir}")
  endif()

  set(KAIWA_SHERPA_ONNX_RUNTIME_LIBS "")
  foreach(_lib IN LISTS _sherpa_runtime)
    list(APPEND KAIWA_SHERPA_ONNX_RUNTIME_LIBS "${_sherpa_root}/lib/${_lib}")
  endforeach()
endif()

add_library(sherpa_onnx::c_api SHARED IMPORTED GLOBAL)
if(WIN32)
  set_target_properties(sherpa_onnx::c_api PROPERTIES
    IMPORTED_LOCATION "${_sherpa_root}/lib/sherpa-onnx-c-api.dll"
    IMPORTED_IMPLIB "${_sherpa_root}/lib/sherpa-onnx-c-api.lib")
elseif(APPLE)
  set_target_properties(sherpa_onnx::c_api PROPERTIES IMPORTED_LOCATION "${_sherpa_root}/lib/libsherpa-onnx-c-api.dylib")
else()
  set_target_properties(sherpa_onnx::c_api PROPERTIES IMPORTED_LOCATION "${_sherpa_root}/lib/libsherpa-onnx-c-api.so")
endif()
set_target_properties(sherpa_onnx::c_api PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${_sherpa_root}/include")
