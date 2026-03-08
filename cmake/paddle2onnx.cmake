# cmake/paddle2onnx.cmake
# Build Paddle2ONNX v1.2.3 C++ library from source for model conversion.
#
# Creates:
#   - ExternalProject: protobuf_ep (v21.12, static, isolated prefix)
#   - ExternalProject: paddle2onnx_ep (v1.2.3, shared DLL, depends on protobuf_ep)
#   - Executable target: paddle2onnx_converter (small CLI tool for model conversion)
#
# The converter tool converts PaddlePaddle inference models (.pdmodel/.pdiparams)
# to ONNX format without requiring Python or pip.
#
# Usage in ppocr_models_download.cmake:
#   ${PADDLE2ONNX_CONVERTER} <pdmodel> <pdiparams> <output.onnx> [opset_version]

include(ExternalProject)

set(P2O_PREFIX "${CMAKE_BINARY_DIR}/externals/paddle2onnx")
set(PROTOBUF_PREFIX "${CMAKE_BINARY_DIR}/externals/protobuf")

# ---------------------------------------------------------------------------
# 1. Download protobuf v21.12 source at CONFIGURE time (fast URL tarball)
# ---------------------------------------------------------------------------
# Paddle2ONNX v1.2.3 requires exactly protobuf v21.12.
# We download at configure time to avoid slow git clones during the build step.
# The tarball extracts to protobuf-21.12/ — we handle this by setting SOURCE_DIR
# explicitly to the extracted directory name.

set(PROTOBUF_TAR "${PROTOBUF_PREFIX}/download/protobuf-21.12.tar.gz")
set(PROTOBUF_SRC "${PROTOBUF_PREFIX}/src/protobuf-21.12")
set(PROTOBUF_URL "https://github.com/protocolbuffers/protobuf/archive/refs/tags/v21.12.tar.gz")

if(NOT EXISTS "${PROTOBUF_SRC}/cmake/CMakeLists.txt")
    message(STATUS "Downloading protobuf v21.12 source...")
    file(MAKE_DIRECTORY "${PROTOBUF_PREFIX}/download")
    file(DOWNLOAD
        "${PROTOBUF_URL}"
        "${PROTOBUF_TAR}"
        SHOW_PROGRESS
        STATUS _dl_status
    )
    list(GET _dl_status 0 _dl_code)
    if(NOT _dl_code EQUAL 0)
        list(GET _dl_status 1 _dl_msg)
        message(FATAL_ERROR "Failed to download protobuf: ${_dl_msg}")
    endif()
    message(STATUS "Extracting protobuf v21.12...")
    file(ARCHIVE_EXTRACT
        INPUT "${PROTOBUF_TAR}"
        DESTINATION "${PROTOBUF_PREFIX}/src"
    )
    if(NOT EXISTS "${PROTOBUF_SRC}/cmake/CMakeLists.txt")
        message(FATAL_ERROR "Protobuf extraction failed: ${PROTOBUF_SRC}/cmake/CMakeLists.txt not found")
    endif()
    message(STATUS "Protobuf source ready at ${PROTOBUF_SRC}")
endif()

# Build protobuf at build time via ExternalProject (download already done).
ExternalProject_Add(protobuf_ep
    DOWNLOAD_COMMAND ""   # Already downloaded at configure time
    SOURCE_DIR      "${PROTOBUF_SRC}"
    SOURCE_SUBDIR   cmake
    PREFIX          "${PROTOBUF_PREFIX}"
    CMAKE_ARGS
        -DCMAKE_INSTALL_PREFIX=${PROTOBUF_PREFIX}/install
        -DCMAKE_BUILD_TYPE=Release
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON
        -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
        -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}
        -DCMAKE_CXX_STANDARD=17
        -Dprotobuf_BUILD_SHARED_LIBS=OFF
        -Dprotobuf_BUILD_TESTS=OFF
        -Dprotobuf_BUILD_PROTOC_BINARIES=ON
        -Dprotobuf_MSVC_STATIC_RUNTIME=OFF
    BUILD_BYPRODUCTS
        "${PROTOBUF_PREFIX}/install/lib/libprotobuf.a"
        "${PROTOBUF_PREFIX}/install/lib/libprotobuf-lite.a"
        "${PROTOBUF_PREFIX}/install/bin/protoc${CMAKE_EXECUTABLE_SUFFIX}"
    LOG_CONFIGURE TRUE
    LOG_BUILD     TRUE
    LOG_INSTALL   TRUE
)

# ---------------------------------------------------------------------------
# 2. Download Paddle2ONNX v1.2.3 source at CONFIGURE time
# ---------------------------------------------------------------------------
# Pure C++ conversion library — no Python, no PaddlePaddle framework needed.
# Reads .pdmodel/.pdiparams via protobuf, outputs ONNX protobuf.
# Git clone is required because submodules (onnx, optimizer) are needed.

set(P2O_SRC "${P2O_PREFIX}/src/paddle2onnx_src")
set(P2O_VERSION "v1.2.3")
set(P2O_REPO "https://github.com/PaddlePaddle/Paddle2ONNX.git")

if(NOT EXISTS "${P2O_SRC}/CMakeLists.txt")
    message(STATUS "Cloning Paddle2ONNX ${P2O_VERSION} (with submodules)...")
    file(MAKE_DIRECTORY "${P2O_PREFIX}/src")

    # Remove any leftover partial clone so git doesn't refuse to re-clone.
    if(EXISTS "${P2O_SRC}")
        file(REMOVE_RECURSE "${P2O_SRC}")
    endif()

    # Retry up to 3 times — CI runners occasionally hit transient network errors.
    set(_p2o_clone_ok FALSE)
    foreach(_attempt RANGE 1 3)
        message(STATUS "  Clone attempt ${_attempt}/3 ...")
        execute_process(
            COMMAND git clone --depth 1 --branch ${P2O_VERSION}
                    ${P2O_REPO}
                    "${P2O_SRC}"
            RESULT_VARIABLE _clone_result
            OUTPUT_VARIABLE _clone_output
            ERROR_VARIABLE  _clone_output   # merge stdout+stderr
            TIMEOUT 120
        )
        if(_clone_result EQUAL 0)
            set(_p2o_clone_ok TRUE)
            break()
        endif()
        message(WARNING "  Clone attempt ${_attempt} failed (code ${_clone_result}): ${_clone_output}")
        # Clean up the failed partial clone before retrying.
        if(EXISTS "${P2O_SRC}")
            file(REMOVE_RECURSE "${P2O_SRC}")
        endif()
        # Brief delay between retries
        execute_process(COMMAND ${CMAKE_COMMAND} -E sleep 5)
    endforeach()

    if(NOT _p2o_clone_ok)
        message(FATAL_ERROR
            "Failed to clone Paddle2ONNX after 3 attempts.\n"
            "Last output: ${_clone_output}\n"
            "Check network connectivity and that ${P2O_REPO} tag ${P2O_VERSION} exists.")
    endif()

    # Initialize submodules separately for better CI compatibility.
    # Retry submodule init as well — it fetches from remote repos.
    set(_p2o_sub_ok FALSE)
    foreach(_attempt RANGE 1 3)
        message(STATUS "  Submodule init attempt ${_attempt}/3 ...")
        execute_process(
            COMMAND git submodule update --init --recursive --depth 1
            WORKING_DIRECTORY "${P2O_SRC}"
            RESULT_VARIABLE _sub_result
            OUTPUT_VARIABLE _sub_output
            ERROR_VARIABLE  _sub_output
            TIMEOUT 120
        )
        if(_sub_result EQUAL 0)
            set(_p2o_sub_ok TRUE)
            break()
        endif()
        message(WARNING "  Submodule attempt ${_attempt} failed (code ${_sub_result}): ${_sub_output}")
        execute_process(COMMAND ${CMAKE_COMMAND} -E sleep 5)
    endforeach()

    if(NOT _p2o_sub_ok)
        message(WARNING "Paddle2ONNX submodule init failed after 3 attempts: ${_sub_output}")
    endif()

    message(STATUS "Paddle2ONNX source ready at ${P2O_SRC}")
endif()

# Build Paddle2ONNX at build time via ExternalProject (download already done).
# Build as shared library (DLL) since the static bundling in Paddle2ONNX has
# multiple MinGW-incompatible code paths. The DLL is only needed at build time
# for model conversion, not shipped with the final application.
#
# PATCH: The onnx submodule's path.h includes <windows.h> which defines the
# OPTIONAL macro (empty), colliding with protobuf-generated enum values.
# We patch path.h to #undef OPTIONAL after including windows.h.
ExternalProject_Add(paddle2onnx_ep
    DOWNLOAD_COMMAND ""   # Already cloned at configure time
    PATCH_COMMAND ${CMAKE_COMMAND}
        -DSOURCE_DIR=${P2O_SRC}
        -P ${CMAKE_SOURCE_DIR}/cmake/patch_p2o_win_macros.cmake
    SOURCE_DIR      "${P2O_SRC}"
    PREFIX          "${P2O_PREFIX}"
    CMAKE_ARGS
        -DCMAKE_INSTALL_PREFIX=${P2O_PREFIX}/install
        -DCMAKE_BUILD_TYPE=Release
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON
        -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
        -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}
        -DCMAKE_CXX_STANDARD=17
        -DCMAKE_PREFIX_PATH=${PROTOBUF_PREFIX}/install
        # onnx submodule has old cmake_minimum_required; allow it on CMake 4.x
        -DCMAKE_POLICY_VERSION_MINIMUM=3.5
        # GCC 15+ no longer implicitly includes <cstdint>; force-include it
        "-DCMAKE_CXX_FLAGS=-include cstdint"
        -DWITH_STATIC=OFF
        -DBUILD_PADDLE2ONNX_PYTHON=OFF
        -DBUILD_PADDLE2ONNX_EXE=OFF
        -DMSVC_STATIC_CRT=OFF
    DEPENDS protobuf_ep
    BUILD_BYPRODUCTS
        "${P2O_PREFIX}/install/lib/libpaddle2onnx.dll.a"
        "${P2O_PREFIX}/install/lib/libpaddle2onnx.dll"
    LOG_CONFIGURE TRUE
    LOG_BUILD     TRUE
    LOG_INSTALL   TRUE
)

# ---------------------------------------------------------------------------
# 3. Build the converter CLI tool
# ---------------------------------------------------------------------------
# A small C++ program that calls paddle2onnx::Export() to convert models.
# Links against the paddle2onnx DLL (import lib) and static protobuf.

set(PADDLE2ONNX_CONVERTER "${CMAKE_BINARY_DIR}/bin/paddle2onnx_converter${CMAKE_EXECUTABLE_SUFFIX}"
    CACHE FILEPATH "Path to the paddle2onnx converter tool" FORCE)

# Imported target for paddle2onnx shared library
add_library(paddle2onnx_shared SHARED IMPORTED)
set_target_properties(paddle2onnx_shared PROPERTIES
    IMPORTED_IMPLIB "${P2O_PREFIX}/install/lib/libpaddle2onnx.dll.a"
    IMPORTED_LOCATION "${P2O_PREFIX}/install/lib/libpaddle2onnx.dll"
)
add_dependencies(paddle2onnx_shared paddle2onnx_ep)

add_library(protobuf_static STATIC IMPORTED)
set_target_properties(protobuf_static PROPERTIES
    IMPORTED_LOCATION "${PROTOBUF_PREFIX}/install/lib/libprotobuf.a"
)
add_dependencies(protobuf_static protobuf_ep)

add_executable(paddle2onnx_converter
    "${CMAKE_SOURCE_DIR}/tools/paddle2onnx_converter.cc"
)
target_include_directories(paddle2onnx_converter PRIVATE
    "${P2O_PREFIX}/install/include"
    "${PROTOBUF_PREFIX}/install/include"
)
target_link_libraries(paddle2onnx_converter PRIVATE
    paddle2onnx_shared
)
# On MinGW, may need pthread
if(MINGW OR UNIX)
    target_link_libraries(paddle2onnx_converter PRIVATE pthread)
endif()

add_dependencies(paddle2onnx_converter paddle2onnx_ep protobuf_ep)

set_target_properties(paddle2onnx_converter PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

# Copy the DLL next to the converter so it can find it at runtime
add_custom_command(TARGET paddle2onnx_converter POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${P2O_PREFIX}/install/lib/libpaddle2onnx.dll"
        "${CMAKE_BINARY_DIR}/bin/"
    COMMENT "Copying libpaddle2onnx.dll to build/bin/"
)

message(STATUS "Paddle2ONNX: C++ converter will be built at ${PADDLE2ONNX_CONVERTER}")
