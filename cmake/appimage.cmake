# One AppImage per application (spec 026 T043, research R15).
#
# kaiwa_add_appimage(TARGET <app target> NAME <file name stem> ID <desktop id>
#                    ICONS <icon name from kaiwa_embed_icon> OUTPUT_TARGET <target to add>)
#
# The target runs cmake/appimage_build.cmake after the application is
# built: an AppDir with the binary, its desktop entry, AppStream metadata
# and icons; linuxdeploy bundles the libraries the host cannot be assumed
# to have and leaves the rest (GL, X11, Wayland, glibc) to the host; GCC 13's
# libstdc++ rides along for AppRun to use where the system's is older;
# appimagetool wraps it with the static type-2 runtime. The three tools are
# pinned by SHA-256 and fetched once into ${CMAKE_BINARY_DIR}/appimage-tools.
#
# Output: ${CMAKE_BINARY_DIR}/<NAME>-<version>-x86_64.AppImage

function(kaiwa_add_appimage)
  if(NOT (UNIX AND NOT APPLE AND NOT ANDROID))
    return()
  endif()
  cmake_parse_arguments(A "" "TARGET;NAME;ID;ICONS;OUTPUT_TARGET" "" ${ARGN})
  set(_output "${CMAKE_BINARY_DIR}/${A_NAME}-${KAIWA_VERSION}-x86_64.AppImage")
  add_custom_target(${A_OUTPUT_TARGET}
    COMMAND ${CMAKE_COMMAND}
      -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
      -DBINARY_DIR=${CMAKE_BINARY_DIR}
      -DAPP_NAME=${A_NAME}
      -DAPP_BINARY=$<TARGET_FILE:${A_TARGET}>
      -DAPP_ID=${A_ID}
      -DICON_DIR=${CMAKE_BINARY_DIR}/icons/${A_ICONS}
      -DCXX_COMPILER=${CMAKE_CXX_COMPILER}
      -DOUTPUT=${_output}
      -P ${CMAKE_SOURCE_DIR}/cmake/appimage_build.cmake
    DEPENDS ${A_TARGET} kaiwa_icon_${A_ICONS}
    COMMENT "AppImage: ${_output}"
    VERBATIM
    USES_TERMINAL)
endfunction()
