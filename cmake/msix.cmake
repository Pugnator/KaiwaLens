# MSIX is a separate, unsigned package candidate, built from this build tree.
function(kaiwa_add_msix target)
  if(NOT WIN32)
    return()
  endif()
  set(KAIWA_MSIX_IDENTITY "KaiwaLens.Development" CACHE STRING "MSIX identity from Partner Center; default is development only")
  set(KAIWA_MSIX_PUBLISHER "CN=KaiwaLens Development" CACHE STRING "MSIX publisher identity; must match signing certificate or Partner Center")
  set(KAIWA_MSIX_PUBLISHER_NAME "KaiwaLens" CACHE STRING "MSIX publisher display name")
  find_package(Python3 COMPONENTS Interpreter REQUIRED)
  find_program(KAIWA_POWERSHELL_EXECUTABLE NAMES pwsh powershell
    HINTS "$ENV{WINDIR}/System32/WindowsPowerShell/v1.0" REQUIRED)
  add_custom_target(BuildMSIX
    COMMAND "${KAIWA_POWERSHELL_EXECUTABLE}" -NoProfile -ExecutionPolicy Bypass
      -File "${CMAKE_SOURCE_DIR}/tools/build_msix.ps1"
      -PythonExecutable "${Python3_EXECUTABLE}"
      -BuildDir "${CMAKE_BINARY_DIR}" -SourceDir "${CMAKE_SOURCE_DIR}"
      -Version "${KAIWA_VERSION_MAJOR}.${KAIWA_VERSION_MINOR}.${KAIWA_VERSION_PATCH}.0"
      -IdentityName "${KAIWA_MSIX_IDENTITY}" -Publisher "${KAIWA_MSIX_PUBLISHER}"
      -PublisherDisplayName "${KAIWA_MSIX_PUBLISHER_NAME}"
    DEPENDS ${target} KAIWA_CORE
    COMMENT "Generating validated unsigned KaiwaLens MSIX"
    VERBATIM)
  if(TARGET KAIWA_CLI)
    add_dependencies(BuildMSIX KAIWA_CLI)
  endif()
  if(TARGET CopyRuntimeDeps)
    add_dependencies(BuildMSIX CopyRuntimeDeps)
  endif()
endfunction()
