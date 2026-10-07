# The Windows build, cross-compiled from macOS or Linux (owner, 2026-10-07).
#
# mingw-w64's GCC targets UCRT, as MSYS2's UCRT64 does, and the libraries
# the Windows build takes from an MSYS2 prefix come from MSYS2's own UCRT64
# packages, unpacked by tools/msys2_sysroot.py into KAIWA_MSYS2_SYSROOT
# (the win64-cross preset sets it). The compiler's runtime (libgcc,
# libstdc++, winpthreads) is the cross compiler's own.

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR AMD64)
set(_kaiwa_triple x86_64-w64-mingw32)

find_program(CMAKE_C_COMPILER ${_kaiwa_triple}-gcc PATHS /opt/homebrew/bin /usr/local/bin /usr/bin REQUIRED)
find_program(CMAKE_CXX_COMPILER ${_kaiwa_triple}-g++ PATHS /opt/homebrew/bin /usr/local/bin /usr/bin REQUIRED)
find_program(CMAKE_RC_COMPILER ${_kaiwa_triple}-windres PATHS /opt/homebrew/bin /usr/local/bin /usr/bin REQUIRED)

# CMake's compiler checks are projects of their own: they need it handed on.
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES KAIWA_MSYS2_SYSROOT)
if(NOT KAIWA_MSYS2_SYSROOT)
  message(FATAL_ERROR "Set KAIWA_MSYS2_SYSROOT to the folder tools/msys2_sysroot.py installed into")
endif()
set(KAIWA_MSYS2_PREFIX "${KAIWA_MSYS2_SYSROOT}/ucrt64")

# Libraries, headers and packages from the target's trees only; programs
# (python, git, ninja) from the host.
execute_process(COMMAND ${CMAKE_C_COMPILER} -print-sysroot OUTPUT_VARIABLE _kaiwa_gcc_sysroot
                OUTPUT_STRIP_TRAILING_WHITESPACE)
set(CMAKE_FIND_ROOT_PATH "${KAIWA_MSYS2_PREFIX}" "${_kaiwa_gcc_sysroot}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# The runtime DLLs: an MSYS2 prefix keeps the compiler's (libstdc++,
# libgcc_s, winpthread) in ucrt64/bin beside the libraries', and the build
# copies them from there into build/bin for the installer. The cross
# compiler keeps its own in its sysroot, so they join MSYS2's here, and
# KAIWA_MINGW_BIN_DIR names the folder in place of the compiler's.
set(KAIWA_MINGW_BIN_DIR "${KAIWA_MSYS2_PREFIX}/bin")
foreach(_kaiwa_dll libstdc++-6.dll libgcc_s_seh-1.dll libwinpthread-1.dll)
  foreach(_kaiwa_dir lib bin)
    set(_kaiwa_from "${_kaiwa_gcc_sysroot}/${_kaiwa_triple}/${_kaiwa_dir}/${_kaiwa_dll}")
    if(EXISTS "${_kaiwa_from}" AND IS_DIRECTORY "${KAIWA_MINGW_BIN_DIR}")
      file(COPY_FILE "${_kaiwa_from}" "${KAIWA_MINGW_BIN_DIR}/${_kaiwa_dll}" ONLY_IF_DIFFERENT)
    endif()
  endforeach()
endforeach()
