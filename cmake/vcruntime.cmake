# cmake/vcruntime.cmake
# Bundle the MSVC runtime that onnxruntime.dll needs (issue #311).
#
# We build with MinGW/UCRT64, so nothing of ours needs the MSVC runtime. But
# the prebuilt onnxruntime.dll is compiled with MSVC and imports MSVCP140.dll,
# VCRUNTIME140.dll and VCRUNTIME140_1.dll. kaiwa_app.exe imports onnxruntime
# statically, so on a machine without the Visual C++ Redistributable the app
# does not merely lose OCR — it fails to start, with a Windows loader error
# that names none of this.
#
# It works on a developer box only because Visual Studio (or something else)
# already put those DLLs in System32. That is exactly the kind of dependency
# that is invisible until someone else installs the build.
#
# These three DLLs are on Microsoft's redistributable list and app-local
# deployment ("local deployment" in the VC++ deployment docs) is supported, so
# they are copied next to the executables and picked up by the installer's
# existing bin/*.dll glob and by the release ZIP.
#
# Source them from the Visual Studio Redist directory, which exists for this
# purpose — never from System32, which is the running system's copy.

set(_VCRT_NAMES MSVCP140.dll VCRUNTIME140.dll VCRUNTIME140_1.dll)
if(MSVC)
  list(APPEND _VCRT_NAMES MSVCP140_1.dll MSVCP140_2.dll MSVCP140_atomic_wait.dll concrt140.dll)
endif()

function(kaiwa_bundle_vcruntime)
    if(NOT WIN32)
        return()
    endif()

    set(_candidates "")

    # Set inside a VS developer prompt; most precise when available.
    if(DEFINED ENV{VCToolsRedistDir})
        file(TO_CMAKE_PATH "$ENV{VCToolsRedistDir}" _redist_env)
        list(APPEND _candidates "${_redist_env}/x64/Microsoft.VC143.CRT"
                                "${_redist_env}/x64/Microsoft.VC142.CRT"
                                "${_redist_env}/x64/Microsoft.VC141.CRT")
    endif()

    # Otherwise search the standard install roots. GitHub's windows runners use
    # Enterprise; developer machines are usually Community.
    foreach(_root
            "C:/Program Files/Microsoft Visual Studio"
            "C:/Program Files (x86)/Microsoft Visual Studio")
        file(GLOB _globbed "${_root}/*/*/VC/Redist/MSVC/*/x64/Microsoft.VC*.CRT")
        list(APPEND _candidates ${_globbed})
    endforeach()

    # Prefer the highest version: the glob returns them in ascending order.
    list(REVERSE _candidates)

    set(_found_dir "")
    foreach(_dir IN LISTS _candidates)
        set(_complete TRUE)
        foreach(_name IN LISTS _VCRT_NAMES)
            if(NOT EXISTS "${_dir}/${_name}")
                set(_complete FALSE)
                break()
            endif()
        endforeach()
        if(_complete)
            set(_found_dir "${_dir}")
            break()
        endif()
    endforeach()

    if(NOT _found_dir)
        # Loud, and phrased so the consequence is unmistakable: a package built
        # without these starts on the build machine and fails everywhere else.
        message(WARNING
            "MSVC runtime redistributables (MSVCP140.dll, VCRUNTIME140.dll, "
            "VCRUNTIME140_1.dll) were not found.\n"
            "onnxruntime.dll imports them and kaiwa_app.exe imports onnxruntime, "
            "so an installer built here will FAIL TO START on any machine "
            "without the Visual C++ Redistributable — including every test "
            "machine that is not a developer box.\n"
            "Install the VS Build Tools (which provide VC/Redist/MSVC/...), or "
            "ship VC_redist.x64.exe with the installer instead.")
        return()
    endif()

    message(STATUS "MSVC runtime for onnxruntime: ${_found_dir}")

    foreach(_name IN LISTS _VCRT_NAMES)
        # configure_file copies at configure time and re-copies when the source
        # changes, which is what we want: no build-time custom target needed and
        # the files exist before the installer or ZIP is assembled.
        configure_file("${_found_dir}/${_name}"
                       "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/${_name}" COPYONLY)
    endforeach()
endfunction()
