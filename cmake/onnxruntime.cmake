# cmake/onnxruntime.cmake
# Auto-download and configure ONNX Runtime: Windows x64 (MinGW/GCC
# compatible), Linux x64 (spec 026 T033), and macOS on x86_64 or arm64,
# whichever this machine is (spec 028 T004).
#
# Creates imported target: onnxruntime::onnxruntime
# Sets ONNXRUNTIME_DIR, ONNXRUNTIME_DLL_PATH (the runtime library to ship
# beside the binaries: onnxruntime.dll, libonnxruntime.so.<version> by its
# soname, or libonnxruntime.<version>.dylib by its install name) and
# ONNXRUNTIME_RUNTIME_NAME (the file name it ships under).

set(ONNXRUNTIME_VERSION "1.28.2" CACHE STRING "ONNX Runtime version to download")
set(ONNXRUNTIME_DIR "${CMAKE_BINARY_DIR}/externals/onnxruntime" CACHE PATH "ONNX Runtime extracted directory")

if(WIN32)
    set(_ORT_ZIP_NAME "onnxruntime-win-x64-${ONNXRUNTIME_VERSION}")
    set(_ORT_ARCHIVE_EXT "zip")
    # Pinned (2026-10-14) from the digest GitHub publishes for the 1.28.2
    # release asset, 78620837 bytes. A different version needs its own hash.
    if(ONNXRUNTIME_VERSION STREQUAL "1.28.2")
        set(_ORT_HASH_ARGS EXPECTED_HASH SHA256=c4eedd29489d5feca21866d054638416f3655bf6b18851b3b6b85c8313e95c35)
    else()
        message(FATAL_ERROR "ONNX Runtime ${ONNXRUNTIME_VERSION} for Windows has no pinned SHA-256 in cmake/onnxruntime.cmake")
    endif()
elseif(APPLE)
    # Apple Silicon only. Microsoft publishes 1.28.2 for arm64 and no longer
    # for Intel or as a universal2 archive, so a universal macOS bundle
    # (KAIWA_MACOS_RELEASE) cannot be made from its releases. Pinned
    # (2026-10-14) from the digest GitHub publishes for the release asset,
    # 32093967 bytes.
    list(LENGTH CMAKE_OSX_ARCHITECTURES _ORT_ARCH_COUNT)
    if(_ORT_ARCH_COUNT GREATER 1 OR NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64)$")
        message(FATAL_ERROR "ONNX Runtime ${ONNXRUNTIME_VERSION} is published for macOS on Apple Silicon only; "
                            "a universal2 or Intel build needs another source for it (cmake/onnxruntime.cmake)")
    endif()
    set(_ORT_ARCH "arm64")
    set(_ORT_SHA256 c4fceacfc53765d0869dc9180c31ec91054d149017a99d1e80ffe28dc79596de)
    set(_ORT_ZIP_NAME "onnxruntime-osx-${_ORT_ARCH}-${ONNXRUNTIME_VERSION}")
    set(_ORT_ARCHIVE_EXT "tgz")
    if(ONNXRUNTIME_VERSION STREQUAL "1.28.2")
        set(_ORT_HASH_ARGS EXPECTED_HASH SHA256=${_ORT_SHA256})
    else()
        message(FATAL_ERROR "ONNX Runtime ${ONNXRUNTIME_VERSION} for macOS has no pinned SHA-256 in cmake/onnxruntime.cmake")
    endif()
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
set(_ORT_URL "https://github.com/microsoft/onnxruntime/releases/download/v${ONNXRUNTIME_VERSION}/${_ORT_ZIP_NAME}.${_ORT_ARCHIVE_EXT}")
set(_ORT_MARKER "${ONNXRUNTIME_DIR}/include/onnxruntime_cxx_api.h")

# ---------------------------------------------------------------------------
# 1. Download + extract if not already present
# ---------------------------------------------------------------------------
if(NOT EXISTS "${_ORT_MARKER}")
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

    # The archive extracts to a subdirectory named onnxruntime-<os>-x64-<version>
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
    set(_ORT_SO "${ONNXRUNTIME_DIR}/lib/libonnxruntime.so.${ONNXRUNTIME_VERSION}")
    if(NOT TARGET onnxruntime::onnxruntime)
        add_library(onnxruntime::onnxruntime SHARED IMPORTED GLOBAL)
        set_target_properties(onnxruntime::onnxruntime PROPERTIES
            IMPORTED_LOCATION "${_ORT_SO}"
            IMPORTED_SONAME "libonnxruntime.so.${ONNXRUNTIME_VERSION}"
            INTERFACE_INCLUDE_DIRECTORIES "${ONNXRUNTIME_DIR}/include"
        )
    endif()
    set(ONNXRUNTIME_DLL_PATH "${_ORT_SO}" CACHE FILEPATH "The ONNX Runtime library to ship" FORCE)
    set(ONNXRUNTIME_RUNTIME_NAME "libonnxruntime.so.${ONNXRUNTIME_VERSION}" CACHE STRING "" FORCE)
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

message(STATUS "ONNX Runtime: ${ONNXRUNTIME_DIR} (implib: ${_ORT_IMPLIB})")
