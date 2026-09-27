# Builds one AppImage (spec 026 T043, research R15). Run by the target
# cmake/appimage.cmake defines, as `cmake -P` with:
#   SOURCE_DIR BINARY_DIR APP_NAME APP_BINARY APP_ID ICON_DIR CXX_COMPILER OUTPUT
cmake_minimum_required(VERSION 3.21)

foreach(_var SOURCE_DIR BINARY_DIR APP_NAME APP_BINARY APP_ID ICON_DIR CXX_COMPILER OUTPUT)
  if(NOT ${_var})
    message(FATAL_ERROR "appimage_build.cmake: ${_var} is not set")
  endif()
endforeach()

# ── The tools, pinned (2026-09-27; each hash matches the digest GitHub
#    publishes for the asset) ─────────────────────────────────────────────
set(_tools "${BINARY_DIR}/appimage-tools")
function(_fetch name url sha)
  set(_path "${_tools}/${name}")
  if(EXISTS "${_path}")
    file(SHA256 "${_path}" _have)
    if(_have STREQUAL sha)
      return()
    endif()
    file(REMOVE "${_path}")
  endif()
  message(STATUS "AppImage: fetching ${name}")
  file(DOWNLOAD "${url}" "${_path}" EXPECTED_HASH SHA256=${sha} TLS_VERIFY ON STATUS _status)
  list(GET _status 0 _code)
  if(NOT _code EQUAL 0)
    message(FATAL_ERROR "AppImage: could not fetch ${url}: ${_status}")
  endif()
  file(CHMOD "${_path}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ
                                    WORLD_EXECUTE)
endfunction()
_fetch(linuxdeploy-x86_64.AppImage
       "https://github.com/linuxdeploy/linuxdeploy/releases/download/1-alpha-20251107-1/linuxdeploy-x86_64.AppImage"
       c20cd71e3a4e3b80c3483cef793cda3f4e990aca14014d23c544ca3ce1270b4d)
_fetch(appimagetool-x86_64.AppImage
       "https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage"
       ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0)
# The static type-2 runtime, named rather than left to appimagetool, which
# would otherwise fetch whatever is newest while building.
_fetch(runtime-x86_64
       "https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64"
       2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d)

# ── The AppDir ──────────────────────────────────────────────────────────
set(_work "${BINARY_DIR}/appimage/${APP_NAME}")
set(_appdir "${_work}/AppDir")
file(REMOVE_RECURSE "${_work}")
file(MAKE_DIRECTORY "${_appdir}/usr/bin" "${_appdir}/usr/share/metainfo" "${_appdir}/usr/share/kaiwalens")

get_filename_component(_binary_name "${APP_BINARY}" NAME)
file(COPY "${APP_BINARY}" DESTINATION "${_appdir}/usr/bin")
file(COPY "${SOURCE_DIR}/packaging/linux/${APP_ID}.metainfo.xml" DESTINATION "${_appdir}/usr/share/metainfo")

# Every icon size, each named as the desktop entry's Icon= for linuxdeploy.
file(GLOB _pngs "${ICON_DIR}/*.png")
if(NOT _pngs)
  message(FATAL_ERROR "AppImage: no icons in ${ICON_DIR}")
endif()
set(_icon_args)
foreach(_png IN LISTS _pngs)
  get_filename_component(_size "${_png}" NAME_WE)
  file(MAKE_DIRECTORY "${_work}/icons/${_size}")
  file(COPY_FILE "${_png}" "${_work}/icons/${_size}/${APP_ID}.png")
  list(APPEND _icon_args --icon-file "${_work}/icons/${_size}/${APP_ID}.png")
endforeach()

set(APPIMAGE_NAME "${APP_NAME}")
set(APPIMAGE_BINARY "${_binary_name}")
configure_file("${SOURCE_DIR}/packaging/linux/AppRun.in" "${_work}/AppRun" @ONLY NEWLINE_STYLE UNIX)
file(CHMOD "${_work}/AppRun" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ
                                         WORLD_EXECUTE)

# linuxdeploy: the libraries, with $ORIGIN rpaths; the desktop entry and the
# icons into place. As an AppImage itself, it runs extracted: a build
# container has no FUSE.
execute_process(
  COMMAND ${CMAKE_COMMAND} -E env APPIMAGE_EXTRACT_AND_RUN=1 NO_APPSTREAM=1
          "${_tools}/linuxdeploy-x86_64.AppImage" --appdir "${_appdir}" --executable "${_appdir}/usr/bin/${_binary_name}"
          --desktop-file "${SOURCE_DIR}/packaging/linux/${APP_ID}.desktop" ${_icon_args} --custom-apprun "${_work}/AppRun"
  WORKING_DIRECTORY "${_work}"
  RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0)
  message(FATAL_ERROR "AppImage: linuxdeploy failed (${_rc})")
endif()

# GCC 13's libstdc++, which linuxdeploy leaves to the host by design: AppRun
# uses it only where the host's is older (Ubuntu 22.04's is).
execute_process(COMMAND "${CXX_COMPILER}" -print-file-name=libstdc++.so.6 OUTPUT_VARIABLE _libstdcxx
                OUTPUT_STRIP_TRAILING_WHITESPACE)
file(REAL_PATH "${_libstdcxx}" _libstdcxx_real)
if(NOT _libstdcxx_real MATCHES "libstdc\\+\\+\\.so\\.6\\.0\\.([0-9]+)$")
  message(FATAL_ERROR "AppImage: cannot tell the version of ${_libstdcxx_real}")
endif()
set(_libstdcxx_minor "${CMAKE_MATCH_1}")
file(MAKE_DIRECTORY "${_appdir}/usr/optional/libstdc++")
file(COPY_FILE "${_libstdcxx_real}" "${_appdir}/usr/optional/libstdc++/libstdc++.so.6")
file(WRITE "${_appdir}/usr/optional/libstdc++/version" "${_libstdcxx_minor}\n")

# appimagetool: the AppDir behind the pinned static runtime.
file(REMOVE "${OUTPUT}")
execute_process(
  COMMAND ${CMAKE_COMMAND} -E env APPIMAGE_EXTRACT_AND_RUN=1 ARCH=x86_64
          "${_tools}/appimagetool-x86_64.AppImage" --runtime-file "${_tools}/runtime-x86_64" --no-appstream
          "${_appdir}" "${OUTPUT}"
  WORKING_DIRECTORY "${_work}"
  RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0 OR NOT EXISTS "${OUTPUT}")
  message(FATAL_ERROR "AppImage: appimagetool failed (${_rc})")
endif()
file(SIZE "${OUTPUT}" _bytes)
math(EXPR _mb "${_bytes} / 1048576")
message(STATUS "AppImage: ${OUTPUT} (${_mb} MB; libstdc++ 6.0.${_libstdcxx_minor} bundled)")
