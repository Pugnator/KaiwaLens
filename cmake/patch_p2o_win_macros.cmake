# cmake/patch_p2o_win_macros.cmake
# Patches onnx/common/path.h to #undef OPTIONAL after <windows.h> inclusion.
# The Windows OPTIONAL macro (defined empty in minwindef.h) conflicts with
# protobuf-generated enum values in onnx-data.pb.h.
#
# Usage: cmake -DSOURCE_DIR=<p2o_src> -P patch_p2o_win_macros.cmake

if(NOT DEFINED SOURCE_DIR)
    message(FATAL_ERROR "SOURCE_DIR must be defined")
endif()

set(_file "${SOURCE_DIR}/third_party/onnx/onnx/common/path.h")
if(NOT EXISTS "${_file}")
    message(WARNING "patch_p2o_win_macros: ${_file} not found, skipping")
    return()
endif()

file(READ "${_file}" _content)

# Check if already patched
if(_content MATCHES "#undef OPTIONAL")
    message(STATUS "patch_p2o_win_macros: already patched")
    return()
endif()

# Insert #undef OPTIONAL after #include <windows.h>
string(REPLACE
    "#include <windows.h>"
    "#include <windows.h>\n// Fix: OPTIONAL macro from minwindef.h clashes with protobuf-generated enum values\n#undef OPTIONAL"
    _patched "${_content}")

if(_patched STREQUAL _content)
    message(WARNING "patch_p2o_win_macros: pattern not found in ${_file}")
else()
    file(WRITE "${_file}" "${_patched}")
    message(STATUS "patch_p2o_win_macros: patched ${_file}")
endif()
