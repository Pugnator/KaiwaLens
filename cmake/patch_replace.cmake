# cmake/patch_replace.cmake
# Simple file patching: replace OLD_TEXT with NEW_TEXT in FILE.
# Usage: cmake -DFILE=<path> -DOLD_TEXT=<old> -DNEW_TEXT=<new> -P patch_replace.cmake

if(NOT DEFINED FILE OR NOT DEFINED OLD_TEXT OR NOT DEFINED NEW_TEXT)
    message(FATAL_ERROR "Usage: cmake -DFILE=<path> -DOLD_TEXT=<old> -DNEW_TEXT=<new> -P patch_replace.cmake")
endif()

file(READ "${FILE}" _content)
string(REPLACE "${OLD_TEXT}" "${NEW_TEXT}" _patched "${_content}")
if(_patched STREQUAL _content)
    message(STATUS "patch_replace: no change needed in ${FILE}")
else()
    file(WRITE "${FILE}" "${_patched}")
    message(STATUS "patch_replace: patched ${FILE}")
endif()
