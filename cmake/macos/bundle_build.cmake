# Builds KaiwaLens.app (spec 028 T016, T017, T022; research R12). Run after
# the application by the target cmake/macos/bundle.cmake defines, as
# `cmake -P` with:
#   SOURCE_DIR BINARY_DIR APP_BINARY BUNDLE ICON VERSION VERSION4 MINIMUM
#   CA_BUNDLE MODELS_DIR IDENTITY
#
# A developer build, not a release (FR-016): no disk image, no notarization.
# Like the .deb (cmake/deb_build.cmake), a staged tree rather than CMake's
# MACOSX_BUNDLE, so build/bin keeps the plain kaiwa_app the tests and the
# developer loop use.
cmake_minimum_required(VERSION 3.21)

foreach(_var SOURCE_DIR BINARY_DIR APP_BINARY BUNDLE ICON VERSION VERSION4 MINIMUM CA_BUNDLE MODELS_DIR IDENTITY)
  if(NOT DEFINED ${_var} OR "${${_var}}" STREQUAL "")
    message(FATAL_ERROR "bundle_build.cmake: ${_var} is not set")
  endif()
endforeach()

set(_contents "${BUNDLE}/Contents")
set(_macos "${_contents}/MacOS")
set(_frameworks "${_contents}/Frameworks")
set(_resources "${_contents}/Resources")
# Rebuilt whole each time: what a signed bundle holds is exactly what this
# script put there, and nothing left from an earlier build.
file(REMOVE_RECURSE "${BUNDLE}")
file(MAKE_DIRECTORY "${_macos}" "${_frameworks}" "${_resources}")

function(run)
  execute_process(COMMAND ${ARGN} RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
  if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "bundle: `${ARGN}` failed (${_rc}):\n${_out}${_err}")
  endif()
endfunction()

# Every @rpath entry of a Mach-O file, so the build tree's can be removed:
# a bundle that still looked in build/bin would pass here and fail on a
# copy anywhere else.
function(rpaths file out)
  execute_process(COMMAND otool -l "${file}" OUTPUT_VARIABLE _load)
  string(REGEX MATCHALL "cmd LC_RPATH\n[^\n]*\n +path ([^\n]*) \\(offset" _entries "${_load}")
  set(_paths)
  foreach(_entry IN LISTS _entries)
    string(REGEX REPLACE ".*path ([^\n]*) \\(offset" "\\1" _path "${_entry}")
    list(APPEND _paths "${_path}")
  endforeach()
  # A universal file answers once per architecture.
  list(REMOVE_DUPLICATES _paths)
  set(${out} "${_paths}" PARENT_SCOPE)
endfunction()

# The libraries a Mach-O file names, without its own id.
function(dependencies file out)
  execute_process(COMMAND otool -L "${file}" OUTPUT_VARIABLE _list)
  string(REPLACE "\n" ";" _lines "${_list}")
  list(REMOVE_AT _lines 0) # "<file>:"
  set(_deps)
  foreach(_line IN LISTS _lines)
    if(_line MATCHES "^[ \t]+([^ \t].*) \\(compatibility")
      list(APPEND _deps "${CMAKE_MATCH_1}")
    endif()
  endforeach()
  list(REMOVE_DUPLICATES _deps)
  set(${out} "${_deps}" PARENT_SCOPE)
endfunction()

# ── The program ───────────────────────────────────────────────────────
file(COPY_FILE "${APP_BINARY}" "${_macos}/kaiwa_app")

# ── Its libraries, into Contents/Frameworks ───────────────────────────
# Everything it loads from outside the system: ours from build/bin
# (kaiwa_core, GLFW, curl, ONNX Runtime ...) and Homebrew's (OpenSSL,
# libarchive, zstd ...), which a Mac without Homebrew does not have.
get_filename_component(_bin "${APP_BINARY}" DIRECTORY)
file(GET_RUNTIME_DEPENDENCIES
  EXECUTABLES "${APP_BINARY}"
  DIRECTORIES "${_bin}"
  RESOLVED_DEPENDENCIES_VAR _resolved
  UNRESOLVED_DEPENDENCIES_VAR _unresolved
  POST_EXCLUDE_REGEXES "^/usr/lib/" "^/System/")
if(_unresolved)
  message(FATAL_ERROR "bundle: cannot find ${_unresolved}")
endif()
set(_ours)
foreach(_lib IN LISTS _resolved)
  get_filename_component(_name "${_lib}" NAME)
  file(REAL_PATH "${_lib}" _real)
  file(COPY_FILE "${_real}" "${_frameworks}/${_name}")
  file(CHMOD "${_frameworks}/${_name}" PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
  list(APPEND _ours "${_name}")
endforeach()

# Each file names the others as @rpath/<name>, and finds them through one
# rpath: Contents/Frameworks.
file(GLOB _libs "${_frameworks}/*")
foreach(_file IN LISTS _libs ITEMS "${_macos}/kaiwa_app")
  get_filename_component(_self "${_file}" NAME)
  set(_changes)
  dependencies("${_file}" _deps)
  foreach(_dep IN LISTS _deps)
    get_filename_component(_name "${_dep}" NAME)
    if(_name IN_LIST _ours AND NOT _dep STREQUAL "@rpath/${_name}")
      list(APPEND _changes -change "${_dep}" "@rpath/${_name}")
    endif()
  endforeach()
  rpaths("${_file}" _old)
  foreach(_path IN LISTS _old)
    list(APPEND _changes -delete_rpath "${_path}")
  endforeach()
  if(_file STREQUAL "${_macos}/kaiwa_app")
    list(APPEND _changes -add_rpath "@executable_path/../Frameworks")
  else()
    list(APPEND _changes -id "@rpath/${_self}")
  endif()
  if(_changes)
    run(install_name_tool ${_changes} "${_file}")
  endif()
endforeach()
list(JOIN _ours " " _ours_list)
message(STATUS "bundle: Frameworks: ${_ours_list}")

# ── Resources: what the program ships ─────────────────────────────────
file(COPY "${MODELS_DIR}" DESTINATION "${_resources}")
file(COPY_FILE "${CA_BUNDLE}" "${_resources}/ca-bundle.crt")
file(COPY_FILE "${ICON}" "${_resources}/KaiwaLens.icns")
configure_file("${SOURCE_DIR}/cmake/macos/KaiwaLens.Info.plist.in" "${_contents}/Info.plist" @ONLY)

# ── Signing (T017) ────────────────────────────────────────────────────
# The libraries first, then the bundle, which seals them. With the
# developer's own "Apple Development" identity macOS keeps Screen
# Recording across rebuilds; ad hoc ("-") runs, but asks again each time.
foreach(_lib IN LISTS _libs)
  run(codesign --force --sign "${IDENTITY}" --timestamp=none "${_lib}")
endforeach()
run(codesign --force --sign "${IDENTITY}" --timestamp=none "${BUNDLE}")

# ── The check (T022, contracts/build-bundle-ci.md) ────────────────────
# Every library a file in the bundle names is the system's or is in
# Contents/Frameworks; the signature holds.
foreach(_file IN LISTS _libs ITEMS "${_macos}/kaiwa_app")
  dependencies("${_file}" _deps)
  foreach(_dep IN LISTS _deps)
    if(_dep MATCHES "^(/usr/lib/|/System/)")
      continue()
    endif()
    get_filename_component(_name "${_dep}" NAME)
    if(NOT _dep STREQUAL "@rpath/${_name}" OR NOT EXISTS "${_frameworks}/${_name}")
      message(FATAL_ERROR "bundle: ${_file} needs ${_dep}, which is not in Contents/Frameworks")
    endif()
  endforeach()
  rpaths("${_file}" _left)
  foreach(_path IN LISTS _left)
    if(NOT _path MATCHES "^@")
      message(FATAL_ERROR "bundle: ${_file} still searches ${_path}")
    endif()
  endforeach()
endforeach()
run(codesign --verify --deep --strict "${BUNDLE}")
message(STATUS "bundle: ${BUNDLE} (signed: ${IDENTITY})")
