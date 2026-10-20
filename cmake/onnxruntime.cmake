# cmake/onnxruntime.cmake
# Auto-download and configure ONNX Runtime: Windows x64 (MinGW/GCC
# compatible), Linux x64 (spec 026 T033), and macOS arm64. Linux with
# KAIWA_WITH_OPENVINO, and Windows with KAIWA_WITH_DIRECTML, build the runtime
# from source instead. macOS Intel still
# needs a source-built runtime because Microsoft no longer publishes an Intel
# archive; the CoreML provider is selected when the runtime exposes its API.
#
# Creates imported target: onnxruntime::onnxruntime
# Sets ONNXRUNTIME_DIR, ONNXRUNTIME_DLL_PATH (the runtime library to ship
# beside the binaries: onnxruntime.dll, libonnxruntime.so.<major> by its
# soname, or libonnxruntime.<version>.dylib by its install name) and
# ONNXRUNTIME_RUNTIME_NAME (the file name it ships under).

set(ONNXRUNTIME_VERSION "1.28.2" CACHE STRING "ONNX Runtime version to download")
set(ONNXRUNTIME_DIR "${CMAKE_BINARY_DIR}/externals/onnxruntime" CACHE PATH "ONNX Runtime extracted directory")

if(WIN32)
    # What is staged decides, not a stamp: a tree holding the CPU archive is
    # restaged when DirectML is turned on, and the other way round.
    if(KAIWA_WITH_DIRECTML AND NOT EXISTS "${ONNXRUNTIME_DIR}/lib/DirectML.dll")
        file(REMOVE_RECURSE "${ONNXRUNTIME_DIR}")
    elseif(NOT KAIWA_WITH_DIRECTML AND EXISTS "${ONNXRUNTIME_DIR}/lib/DirectML.dll")
        file(REMOVE_RECURSE "${ONNXRUNTIME_DIR}")
    endif()
    if(KAIWA_WITH_DIRECTML)
        # Microsoft's DirectML package stops at 1.24.4, and Hear's sherpa-onnx
        # runs on this same onnxruntime.dll and asks for API 28, so the GPU
        # runtime is built from source at the version Hear needs, with the
        # DirectML redistributable beside it (an hour the first time; the
        # result is kept in %LOCALAPPDATA%\kaiwa-ort for other build trees).
        if(NOT EXISTS "${ONNXRUNTIME_DIR}/include/onnxruntime_cxx_api.h")
            message(STATUS "Staging ONNX Runtime ${ONNXRUNTIME_VERSION} (x64, DirectML); built from source the first time, which takes a while ...")
            execute_process(
                COMMAND powershell -NoProfile -ExecutionPolicy Bypass
                        -File "${CMAKE_SOURCE_DIR}/tools/build_onnxruntime_windows.ps1"
                        "${ONNXRUNTIME_VERSION}" "${ONNXRUNTIME_DIR}"
                RESULT_VARIABLE _ort_build_rc)
            if(NOT _ort_build_rc EQUAL 0)
                message(FATAL_ERROR "Building ONNX Runtime from source failed (rc=${_ort_build_rc})")
            endif()
        endif()
        set(_ORT_FROM_SOURCE TRUE)
    else()
        set(_ORT_ZIP_NAME "onnxruntime-win-x64-${ONNXRUNTIME_VERSION}")
        set(_ORT_ARCHIVE_EXT "zip")
        # Pinned (2026-10-14) from the digest GitHub publishes for the 1.28.2
        # release asset, 78620837 bytes. A different version needs its own hash.
        if(ONNXRUNTIME_VERSION STREQUAL "1.28.2")
            set(_ORT_HASH_ARGS EXPECTED_HASH SHA256=c4eedd29489d5feca21866d054638416f3655bf6b18851b3b6b85c8313e95c35)
        else()
            message(FATAL_ERROR "ONNX Runtime ${ONNXRUNTIME_VERSION} for Windows has no pinned SHA-256 in cmake/onnxruntime.cmake")
        endif()
        set(_ORT_URL "https://github.com/microsoft/onnxruntime/releases/download/v${ONNXRUNTIME_VERSION}/${_ORT_ZIP_NAME}.${_ORT_ARCHIVE_EXT}")
    endif()
elseif(APPLE)
    # Apple Silicon downloads Microsoft's arm64 archive. Intel (x86_64) has no
    # published archive, so with KAIWA_WITH_COREML it is built from source by
    # tools/build_onnxruntime_macos.sh; a universal2 bundle is not supported.
    # Pinned
    # (2026-10-14) from the digest GitHub publishes for the release asset,
    # 32093967 bytes.
    list(LENGTH CMAKE_OSX_ARCHITECTURES _ORT_ARCH_COUNT)
    if(_ORT_ARCH_COUNT EQUAL 1)
        set(_ORT_MAC_ARCH "${CMAKE_OSX_ARCHITECTURES}")
    else()
        set(_ORT_MAC_ARCH "${CMAKE_SYSTEM_PROCESSOR}")
    endif()
    if(_ORT_ARCH_COUNT GREATER 1 OR NOT _ORT_MAC_ARCH MATCHES "^(arm64|aarch64)$")
        # Intel: build the runtime from source, with the CoreML provider.
        # (A universal2 bundle would need both slices lipo'd; not done.)
        if(_ORT_ARCH_COUNT GREATER 1 OR NOT _ORT_MAC_ARCH STREQUAL "x86_64")
            message(FATAL_ERROR "ONNX Runtime ${ONNXRUNTIME_VERSION} is published for macOS on Apple Silicon only; "
                                "a universal2 build is not supported, build arm64 or x86_64 alone")
        endif()
        if(NOT EXISTS "${ONNXRUNTIME_DIR}/include/onnxruntime_cxx_api.h")
            if(NOT KAIWA_WITH_COREML)
                message(FATAL_ERROR "macOS Intel has no prebuilt ONNX Runtime; configure with -DKAIWA_WITH_COREML=ON "
                                    "to build it from source (20-60 minutes, once), or run "
                                    "tools/build_onnxruntime_macos.sh ${ONNXRUNTIME_VERSION} ${ONNXRUNTIME_DIR}")
            endif()
            message(STATUS "Building ONNX Runtime ${ONNXRUNTIME_VERSION} (x86_64, CoreML) from source; this takes a while ...")
            execute_process(
                COMMAND "${CMAKE_SOURCE_DIR}/tools/build_onnxruntime_macos.sh"
                        "${ONNXRUNTIME_VERSION}" "${ONNXRUNTIME_DIR}" x86_64
                RESULT_VARIABLE _ort_build_rc)
            if(NOT _ort_build_rc EQUAL 0)
                message(FATAL_ERROR "Building ONNX Runtime from source failed (rc=${_ort_build_rc})")
            endif()
        endif()
        set(_ORT_FROM_SOURCE TRUE)
    else()
        set(_ORT_ARCH "arm64")
        set(_ORT_SHA256 c4fceacfc53765d0869dc9180c31ec91054d149017a99d1e80ffe28dc79596de)
        set(_ORT_ZIP_NAME "onnxruntime-osx-${_ORT_ARCH}-${ONNXRUNTIME_VERSION}")
        set(_ORT_ARCHIVE_EXT "tgz")
        if(ONNXRUNTIME_VERSION STREQUAL "1.28.2")
            set(_ORT_HASH_ARGS EXPECTED_HASH SHA256=${_ORT_SHA256})
        else()
            message(FATAL_ERROR "ONNX Runtime ${ONNXRUNTIME_VERSION} for macOS has no pinned SHA-256 in cmake/onnxruntime.cmake")
        endif()
    endif()
elseif(KAIWA_WITH_OPENVINO)
    # Microsoft's Linux archive has no OpenVINO provider: build it from source
    # against an installed OpenVINO toolkit (20-60 minutes, once).
    if(NOT EXISTS "${ONNXRUNTIME_DIR}/include/onnxruntime_cxx_api.h")
        message(STATUS "Building ONNX Runtime ${ONNXRUNTIME_VERSION} (Linux, OpenVINO) from source; this takes a while ...")
        execute_process(
            COMMAND "${CMAKE_SOURCE_DIR}/tools/build_onnxruntime_linux.sh"
                    "${ONNXRUNTIME_VERSION}" "${ONNXRUNTIME_DIR}"
            RESULT_VARIABLE _ort_build_rc)
        if(NOT _ort_build_rc EQUAL 0)
            message(FATAL_ERROR "Building ONNX Runtime from source failed (rc=${_ort_build_rc})")
        endif()
    endif()
    set(_ORT_FROM_SOURCE TRUE)
else()
    set(_ORT_ZIP_NAME "onnxruntime-linux-x64-${ONNXRUNTIME_VERSION}")
    set(_ORT_ARCHIVE_EXT "tgz")
    # Pinned (2026-10-14) from the digest GitHub publishes for the 1.28.2
    # release asset, 9128991 bytes. A different version needs its own hash here.
    if(ONNXRUNTIME_VERSION STREQUAL "1.28.2")
        set(_ORT_HASH_ARGS EXPECTED_HASH SHA256=d7209b8751b27b862b0c76332c2e20e203396edb5dab700ecf4bb485cf147415)
    else()
        message(FATAL_ERROR "ONNX Runtime ${ONNXRUNTIME_VERSION} for Linux has no pinned SHA-256 in cmake/onnxruntime.cmake")
    endif()
endif()
if(NOT _ORT_URL)
    set(_ORT_URL "https://github.com/microsoft/onnxruntime/releases/download/v${ONNXRUNTIME_VERSION}/${_ORT_ZIP_NAME}.${_ORT_ARCHIVE_EXT}")
endif()
set(_ORT_MARKER "${ONNXRUNTIME_DIR}/include/onnxruntime_cxx_api.h")

# ---------------------------------------------------------------------------
# 1. Download + extract if not already present
# ---------------------------------------------------------------------------
if(NOT EXISTS "${_ORT_MARKER}" AND NOT _ORT_FROM_SOURCE)
    set(_ORT_ZIP "${CMAKE_BINARY_DIR}/externals/${_ORT_ZIP_NAME}.${_ORT_ARCHIVE_EXT}")
    set(_ORT_EXTRACT "${CMAKE_BINARY_DIR}/externals/_ort_extract")

    if(NOT EXISTS "${_ORT_ZIP}")
        message(STATUS "Downloading ONNX Runtime v${ONNXRUNTIME_VERSION} ...")
        file(DOWNLOAD "${_ORT_URL}" "${_ORT_ZIP}"
             SHOW_PROGRESS
             TIMEOUT 300
             INACTIVITY_TIMEOUT 60 # a stall fails in a minute, not five
             STATUS _dl_status
             ${_ORT_HASH_ARGS}
             TLS_VERIFY ON)
        list(GET _dl_status 0 _dl_code)
        list(GET _dl_status 1 _dl_msg)
        if(NOT _dl_code EQUAL 0)
            file(REMOVE "${_ORT_ZIP}")
            message(FATAL_ERROR
                "Failed to download ONNX Runtime v${ONNXRUNTIME_VERSION}.\n"
                "  URL: ${_ORT_URL}\n"
                "  Error: ${_dl_msg}\n"
                "Manually download and extract to: ${ONNXRUNTIME_DIR}")
        endif()
    endif()

    message(STATUS "Extracting ONNX Runtime ...")
    file(REMOVE_RECURSE "${_ORT_EXTRACT}")
    file(ARCHIVE_EXTRACT INPUT "${_ORT_ZIP}" DESTINATION "${_ORT_EXTRACT}")

    if(EXISTS "${_ORT_EXTRACT}/${_ORT_ZIP_NAME}")
        file(REMOVE_RECURSE "${ONNXRUNTIME_DIR}")
        file(RENAME "${_ORT_EXTRACT}/${_ORT_ZIP_NAME}" "${ONNXRUNTIME_DIR}")
    else()
        # Might extract directly (no subdirectory)
        file(REMOVE_RECURSE "${ONNXRUNTIME_DIR}")
        file(RENAME "${_ORT_EXTRACT}" "${ONNXRUNTIME_DIR}")
    endif()

    file(REMOVE_RECURSE "${_ORT_EXTRACT}")
    file(REMOVE "${_ORT_ZIP}")

    if(NOT EXISTS "${_ORT_MARKER}")
        message(FATAL_ERROR "ONNX Runtime extraction failed — header not found at ${_ORT_MARKER}")
    endif()
    message(STATUS "ONNX Runtime v${ONNXRUNTIME_VERSION} ready at ${ONNXRUNTIME_DIR}")
endif()

# ---------------------------------------------------------------------------
# 2. Generate MinGW import library (.a) from DLL if needed
# ---------------------------------------------------------------------------
set(_ORT_DLL "${ONNXRUNTIME_DIR}/lib/onnxruntime.dll")
set(_ORT_IMPLIB_MSVC "${ONNXRUNTIME_DIR}/lib/onnxruntime.lib")
set(_ORT_IMPLIB_MINGW "${ONNXRUNTIME_DIR}/lib/libonnxruntime.dll.a")

if(MINGW AND NOT EXISTS "${_ORT_IMPLIB_MINGW}")
    find_program(_GENDEF gendef)
    find_program(_DLLTOOL dlltool)
    if(_GENDEF AND _DLLTOOL)
        message(STATUS "Generating MinGW import library for ONNX Runtime ...")
        execute_process(
            COMMAND "${_GENDEF}" "onnxruntime.dll"
            WORKING_DIRECTORY "${ONNXRUNTIME_DIR}/lib"
            RESULT_VARIABLE _gendef_rc)
        if(_gendef_rc EQUAL 0)
            execute_process(
                COMMAND "${_DLLTOOL}"
                    -d "${ONNXRUNTIME_DIR}/lib/onnxruntime.def"
                    -l "${_ORT_IMPLIB_MINGW}"
                    -D onnxruntime.dll
                WORKING_DIRECTORY "${ONNXRUNTIME_DIR}/lib"
                RESULT_VARIABLE _dlltool_rc)
            if(NOT _dlltool_rc EQUAL 0)
                message(WARNING "dlltool failed (rc=${_dlltool_rc}). Will try MSVC .lib as fallback.")
            endif()
        else()
            message(WARNING "gendef failed (rc=${_gendef_rc}). Install mingw-w64-x86_64-tools-git.")
        endif()
    else()
        message(WARNING
            "gendef/dlltool not found. Install with:\n"
            "  pacman -S mingw-w64-x86_64-tools-git\n"
            "Falling back to MSVC .lib import library (may fail with MinGW linker).")
    endif()
endif()

# Choose import library
if(MINGW AND EXISTS "${_ORT_IMPLIB_MINGW}")
    set(_ORT_IMPLIB "${_ORT_IMPLIB_MINGW}")
else()
    set(_ORT_IMPLIB "${_ORT_IMPLIB_MSVC}")
endif()

# ---------------------------------------------------------------------------
# 3. Create imported target
# ---------------------------------------------------------------------------
if(APPLE)
    # macOS: the dylib by its install name, @rpath/libonnxruntime.<version>.dylib
    # as the archive builds it; a bundle carries it in Contents/Frameworks.
    set(_ORT_DYLIB "${ONNXRUNTIME_DIR}/lib/libonnxruntime.${ONNXRUNTIME_VERSION}.dylib")
    if(NOT TARGET onnxruntime::onnxruntime)
        add_library(onnxruntime::onnxruntime SHARED IMPORTED GLOBAL)
        set_target_properties(onnxruntime::onnxruntime PROPERTIES
            IMPORTED_LOCATION "${_ORT_DYLIB}"
            IMPORTED_SONAME "@rpath/libonnxruntime.${ONNXRUNTIME_VERSION}.dylib"
            INTERFACE_INCLUDE_DIRECTORIES "${ONNXRUNTIME_DIR}/include"
        )
    endif()
    set(ONNXRUNTIME_DLL_PATH "${_ORT_DYLIB}" CACHE FILEPATH "The ONNX Runtime library to ship" FORCE)
    set(ONNXRUNTIME_RUNTIME_NAME "libonnxruntime.${ONNXRUNTIME_VERSION}.dylib" CACHE STRING "" FORCE)
    message(STATUS "ONNX Runtime: ${ONNXRUNTIME_DIR} (${_ORT_DYLIB})")
    return()
endif()
if(NOT WIN32)
    # Linux: the shared object by its soname, which is what a binary asks the
    # loader for. It ships in bin/ beside the binaries, found through their
    # $ORIGIN rpath (kaiwa_use_bundled_onnxruntime below).
    # The library's own soname is libonnxruntime.so.<major> (the archive and the
    # source build agree), and the linker records that in every binary's
    # NEEDED, so the copy beside the binaries must carry it.
    string(REGEX REPLACE "^([0-9]+)\\..*" "\\1" _ORT_SO_MAJOR "${ONNXRUNTIME_VERSION}")
    set(_ORT_SONAME "libonnxruntime.so.${_ORT_SO_MAJOR}")
    set(_ORT_SO "${ONNXRUNTIME_DIR}/lib/libonnxruntime.so.${ONNXRUNTIME_VERSION}")
    if(NOT TARGET onnxruntime::onnxruntime)
        add_library(onnxruntime::onnxruntime SHARED IMPORTED GLOBAL)
        set_target_properties(onnxruntime::onnxruntime PROPERTIES
            IMPORTED_LOCATION "${_ORT_SO}"
            IMPORTED_SONAME "${_ORT_SONAME}"
            INTERFACE_INCLUDE_DIRECTORIES "${ONNXRUNTIME_DIR}/include"
        )
    endif()
    set(ONNXRUNTIME_DLL_PATH "${_ORT_SO}" CACHE FILEPATH "The ONNX Runtime library to ship" FORCE)
    set(ONNXRUNTIME_RUNTIME_NAME "${_ORT_SONAME}" CACHE STRING "" FORCE)
    message(STATUS "ONNX Runtime: ${ONNXRUNTIME_DIR} (${_ORT_SO})")
    return()
endif()

if(NOT TARGET onnxruntime::onnxruntime)
    add_library(onnxruntime::onnxruntime SHARED IMPORTED GLOBAL)
    set_target_properties(onnxruntime::onnxruntime PROPERTIES
        IMPORTED_LOCATION "${_ORT_DLL}"
        IMPORTED_IMPLIB "${_ORT_IMPLIB}"
        INTERFACE_INCLUDE_DIRECTORIES "${ONNXRUNTIME_DIR}/include"
    )
endif()

set(ONNXRUNTIME_DLL_PATH "${_ORT_DLL}" CACHE FILEPATH "Path to onnxruntime.dll" FORCE)
set(ONNXRUNTIME_RUNTIME_NAME "onnxruntime.dll" CACHE STRING "" FORCE)
if(EXISTS "${ONNXRUNTIME_DIR}/lib/onnxruntime_providers_shared.dll")
    set(ONNXRUNTIME_PROVIDER_SHARED_DLL_PATH
        "${ONNXRUNTIME_DIR}/lib/onnxruntime_providers_shared.dll"
        CACHE FILEPATH "Optional ONNX Runtime shared provider DLL" FORCE)
endif()
# The DirectML redistributable of a DirectML build: it ships beside
# onnxruntime.dll, which loads it from there before System32's older copy.
if(EXISTS "${ONNXRUNTIME_DIR}/lib/DirectML.dll")
    set(ONNXRUNTIME_DIRECTML_DLL_PATH "${ONNXRUNTIME_DIR}/lib/DirectML.dll"
        CACHE FILEPATH "The DirectML redistributable of a DirectML build" FORCE)
else()
    unset(ONNXRUNTIME_DIRECTML_DLL_PATH CACHE)
endif()

message(STATUS "ONNX Runtime: ${ONNXRUNTIME_DIR} (implib: ${_ORT_IMPLIB})")
