# KaiwaLens.app, the macOS developer build (spec 028 T016, T017; research
# R12). Not a release: no disk image and no notarization (FR-016).
#
# kaiwa_add_macos_bundle(TARGET <app target> OUTPUT_TARGET <target to add>)
#
# After every build of the application, cmake/macos/bundle_build.cmake
# stages build/bin/KaiwaLens.app: the program, its libraries in
# Contents/Frameworks, the models and the CA bundle in Contents/Resources,
# the icon and Info.plist; signs it; and checks it. Beside build/bin's
# build-tree marker, it keeps its files in build/bin; copied anywhere else,
# in ~/Library (data-model.md).
#
# KAIWA_CODESIGN_IDENTITY: the developer's "Apple Development: <name>
# (<team>)" identity (`security find-identity -v -p codesigning`), from the
# cache or the environment. Unset, the bundle is signed ad hoc.

set(KAIWA_CODESIGN_IDENTITY "$ENV{KAIWA_CODESIGN_IDENTITY}" CACHE STRING
    "macOS signing identity for the .app (empty: ad hoc)")

function(kaiwa_add_macos_bundle)
  if(NOT APPLE)
    return()
  endif()
  cmake_parse_arguments(A "" "TARGET;OUTPUT_TARGET" "" ${ARGN})
  find_package(Python3 COMPONENTS Interpreter REQUIRED)
  find_program(KAIWA_ICONUTIL iconutil REQUIRED)

  set(_identity "${KAIWA_CODESIGN_IDENTITY}")
  if(_identity STREQUAL "")
    set(_identity "-")
    message(STATUS "KaiwaLens.app: signed ad hoc; macOS will ask for Screen Recording again after each rebuild "
                   "(set KAIWA_CODESIGN_IDENTITY, docs/BUILDING.md)")
  else()
    message(STATUS "KaiwaLens.app: signed as ${_identity}")
  endif()

  # The icon: the .ico's own sizes, as an .icns (the Windows installer's
  # and the Linux packages' source).
  set(_iconset "${CMAKE_BINARY_DIR}/icons/KaiwaLens.iconset")
  set(_icns "${CMAKE_BINARY_DIR}/icons/KaiwaLens.icns")
  set(_png "${CMAKE_BINARY_DIR}/icons/kaiwa-macos")
  add_custom_command(
    OUTPUT "${_icns}"
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tools/ico_to_png.py" "${CMAKE_SOURCE_DIR}/installer/kaiwa.ico"
            "${_png}" 16 32 64 128 256
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${_iconset}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${_iconset}"
    COMMAND ${CMAKE_COMMAND} -E copy "${_png}/16.png" "${_iconset}/icon_16x16.png"
    COMMAND ${CMAKE_COMMAND} -E copy "${_png}/32.png" "${_iconset}/icon_16x16@2x.png"
    COMMAND ${CMAKE_COMMAND} -E copy "${_png}/32.png" "${_iconset}/icon_32x32.png"
    COMMAND ${CMAKE_COMMAND} -E copy "${_png}/64.png" "${_iconset}/icon_32x32@2x.png"
    COMMAND ${CMAKE_COMMAND} -E copy "${_png}/128.png" "${_iconset}/icon_128x128.png"
    COMMAND ${CMAKE_COMMAND} -E copy "${_png}/256.png" "${_iconset}/icon_128x128@2x.png"
    COMMAND ${CMAKE_COMMAND} -E copy "${_png}/256.png" "${_iconset}/icon_256x256.png"
    COMMAND ${KAIWA_ICONUTIL} -c icns "${_iconset}" -o "${_icns}"
    DEPENDS "${CMAKE_SOURCE_DIR}/installer/kaiwa.ico" "${CMAKE_SOURCE_DIR}/tools/ico_to_png.py"
    COMMENT "KaiwaLens.icns from installer/kaiwa.ico"
    VERBATIM)

  add_custom_target(${A_OUTPUT_TARGET} ALL
    COMMAND ${CMAKE_COMMAND}
      -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
      -DBINARY_DIR=${CMAKE_BINARY_DIR}
      -DAPP_BINARY=$<TARGET_FILE:${A_TARGET}>
      -DBUNDLE=$<TARGET_FILE_DIR:${A_TARGET}>/KaiwaLens.app
      -DICON=${_icns}
      -DVERSION=${KAIWA_VERSION_NUMBERS}
      -DVERSION4=${KAIWA_VERSION_STRING4}
      -DMINIMUM=${CMAKE_OSX_DEPLOYMENT_TARGET}
      -DCA_BUNDLE=${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/ca-bundle.crt
      -DMODELS_DIR=$<TARGET_FILE_DIR:${A_TARGET}>/models
      -DIDENTITY=${_identity}
      -P ${CMAKE_SOURCE_DIR}/cmake/macos/bundle_build.cmake
    DEPENDS ${A_TARGET} "${_icns}" "${CMAKE_SOURCE_DIR}/cmake/macos/bundle_build.cmake"
            "${CMAKE_SOURCE_DIR}/cmake/macos/KaiwaLens.Info.plist.in"
    COMMENT "KaiwaLens.app"
    VERBATIM)
  # The models are what the application reads with (#294).
  if(TARGET PaddleOCRModels)
    add_dependencies(${A_OUTPUT_TARGET} PaddleOCRModels)
  endif()
endfunction()
