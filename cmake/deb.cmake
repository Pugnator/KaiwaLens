# KaiwaLens's .deb for the supported Ubuntu releases (spec 026 T106,
# research R15).
#
# kaiwa_add_deb(TARGET <app target> ICONS <icon name from kaiwa_embed_icon>
#               OUTPUT_TARGET <target to add>)
#
# The target runs cmake/deb_build.cmake after the application is built: a
# staged tree with /usr/bin/kaiwalens, our own libraries in
# /usr/lib/kaiwalens, the OCR models in /usr/share/kaiwalens, the desktop
# entry, AppStream metadata and icons; Depends from dpkg-shlibdeps; then
# dpkg-deb. Needs dpkg-dev on the build machine (the baseline container has
# it).
#
# Output: ${CMAKE_BINARY_DIR}/kaiwalens_<version>_amd64.deb

function(kaiwa_add_deb)
  if(NOT (UNIX AND NOT APPLE AND NOT ANDROID))
    return()
  endif()
  cmake_parse_arguments(A "" "TARGET;ICONS;OUTPUT_TARGET" "" ${ARGN})
  set(_output "${CMAKE_BINARY_DIR}/kaiwalens_${KAIWA_VERSION}_amd64.deb")
  add_custom_target(${A_OUTPUT_TARGET}
    COMMAND ${CMAKE_COMMAND}
      -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
      -DBINARY_DIR=${CMAKE_BINARY_DIR}
      -DAPP_BINARY=$<TARGET_FILE:${A_TARGET}>
      -DMODELS_DIR=$<TARGET_FILE_DIR:${A_TARGET}>/models
      -DICON_DIR=${CMAKE_BINARY_DIR}/icons/${A_ICONS}
      -DVERSION=${KAIWA_VERSION_DEB}
      -DOUTPUT=${_output}
      -P ${CMAKE_SOURCE_DIR}/cmake/deb_build.cmake
    DEPENDS ${A_TARGET} kaiwa_icon_${A_ICONS}
    COMMENT "deb: ${_output}"
    VERBATIM
    USES_TERMINAL)
  # The models are the package's reason to exist: without them it would
  # install an application that cannot read (#294).
  if(TARGET PaddleOCRModels)
    add_dependencies(${A_OUTPUT_TARGET} PaddleOCRModels)
  endif()
endfunction()
