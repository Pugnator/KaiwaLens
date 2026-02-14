# cmake/onnxruntime.cmake
# Auto-download and configure ONNX Runtime for Windows x64 (MinGW/GCC compatible)
#
# Creates imported target: onnxruntime::onnxruntime
# Sets ONNXRUNTIME_DIR, ONNXRUNTIME_DLL_PATH for downstream use

set(ONNXRUNTIME_VERSION "1.17.3" CACHE STRING "ONNX Runtime version to download")
set(ONNXRUNTIME_DIR "${CMAKE_BINARY_DIR}/externals/onnxruntime" CACHE PATH "ONNX Runtime extracted directory")

set(_ORT_ZIP_NAME "onnxruntime-win-x64-${ONNXRUNTIME_VERSION}")
set(_ORT_URL "https://github.com/microsoft/onnxruntime/releases/download/v${ONNXRUNTIME_VERSION}/${_ORT_ZIP_NAME}.zip")
set(_ORT_MARKER "${ONNXRUNTIME_DIR}/include/onnxruntime_cxx_api.h")

# ---------------------------------------------------------------------------
# 1. Download + extract if not already present
# ---------------------------------------------------------------------------
if(NOT EXISTS "${_ORT_MARKER}")
    set(_ORT_ZIP "${CMAKE_BINARY_DIR}/externals/${_ORT_ZIP_NAME}.zip")
    set(_ORT_EXTRACT "${CMAKE_BINARY_DIR}/externals/_ort_extract")

    if(NOT EXISTS "${_ORT_ZIP}")
        message(STATUS "Downloading ONNX Runtime v${ONNXRUNTIME_VERSION} ...")
        file(DOWNLOAD "${_ORT_URL}" "${_ORT_ZIP}"
             SHOW_PROGRESS
             TIMEOUT 300
             STATUS _dl_status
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

    # The zip extracts to a subdirectory named onnxruntime-win-x64-<version>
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
if(NOT TARGET onnxruntime::onnxruntime)
    add_library(onnxruntime::onnxruntime SHARED IMPORTED GLOBAL)
    set_target_properties(onnxruntime::onnxruntime PROPERTIES
        IMPORTED_LOCATION "${_ORT_DLL}"
        IMPORTED_IMPLIB "${_ORT_IMPLIB}"
        INTERFACE_INCLUDE_DIRECTORIES "${ONNXRUNTIME_DIR}/include"
    )
endif()

set(ONNXRUNTIME_DLL_PATH "${_ORT_DLL}" CACHE FILEPATH "Path to onnxruntime.dll" FORCE)

message(STATUS "ONNX Runtime: ${ONNXRUNTIME_DIR} (implib: ${_ORT_IMPLIB})")
