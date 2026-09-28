# Compiler warnings for in-house code, GCC and Clang.
#
# kaiwa_strict_warnings(<target> [VENDORED_SOURCES <file>...])
#
# Our targets built with no warning flags at all, so nothing stopped a new
# warning from landing. The flags come in two sets:
#
#   clean    at zero on that compiler, so always on: a new warning is a
#            regression, and KAIWA_WERROR=ON (for CI) fails the build.
#   pending  not at zero yet on some compiler. Off unless
#            KAIWA_STRICT_PENDING=ON, which is for counting them while
#            they are fixed; a flag moves to clean when its count is zero.
#
# Measured on in-house code with Clang 21, GCC 15 (Linux) and GCC 16
# (MSYS2). A flag that is clean on one compiler and not the other is
# pending only on the one where it fires.
#
# Vendored code is not ours to fix. Its sources never get these flags
# (VENDORED_SOURCES are built with -w, for targets that compile them in),
# and its headers reach our code through SYSTEM include directories -
# kaiwa_vendored() below, and SYSTEM on the include lists that name them -
# so they are not checked either. Without that, -Werror would fail on
# imgui.h.
#
# MSVC: nothing yet. Its warning numbers are a separate measurement.

option(KAIWA_WERROR "Warnings in in-house code are errors" OFF)
option(KAIWA_STRICT_PENDING "Also enable the warnings still being fixed (to count them)" OFF)

set(_kw_c_cxx "$<COMPILE_LANGUAGE:C,CXX>")
set(_kw_gcc "$<CXX_COMPILER_ID:GNU>")
set(_kw_clang "$<CXX_COMPILER_ID:Clang,AppleClang>")

# Clean. -Wextra includes -Wmissing-field-initializers: a struct whose
# trailing fields callers leave out gives those fields a default member
# initialiser, which both compilers accept (designated initialisers do not
# silence it). -Wuseless-cast: a cast that is useless on one system and
# needed on another (uint_fast32_t, time_t, long vs long long) goes through
# the platform-independent type or brace initialisation instead, never a
# deletion.
#
# The conversion family (-Wconversion, -Wsign-conversion; Clang's
# -Wshorten-64-to-32, which -Wconversion does not include there): a value
# changes type where it is really cut - an index into a vector is a
# std::size_t from the start, and an ImGui int, an OpenCV int size, a
# SQLite column or a Lua integer is converted at that boundary, a Lua one
# with a range check (luaCheckInteger). Not a cast just to be quiet.
set(KAIWA_WARN_CLEAN
  -Wall -Wextra -Wpedantic -Wshadow -Wnull-dereference -Wformat=2
  -Wimplicit-fallthrough -Wcast-align -Wundef -Wunreachable-code
  -Wdouble-promotion -Wconversion -Wsign-conversion)
set(KAIWA_WARN_CLEAN_CXX
  -Wnon-virtual-dtor -Woverloaded-virtual -Wzero-as-null-pointer-constant -Wextra-semi
  -Wold-style-cast)
set(KAIWA_WARN_CLEAN_CLANG -Wcomma -Wshorten-64-to-32)
set(KAIWA_WARN_CLEAN_GCC -Wduplicated-cond -Wlogical-op)
set(KAIWA_WARN_CLEAN_GCC_CXX -Wuseless-cast)

# Pending, GCC only:
#   -Wduplicated-branches  zero on GCC 15 (Linux); four on GCC 16 (MSYS2),
#                          all false positives inside GCC's own expansion
#                          of `new (std::nothrow) char[n]` (ac_context.cc,
#                          ac_session.cc) - its two array-length branches
#                          both yield nullptr. Nothing in our code to fix.
set(KAIWA_WARN_PENDING)
set(KAIWA_WARN_PENDING_CXX)
set(KAIWA_WARN_PENDING_CLANG)
set(KAIWA_WARN_PENDING_GCC -Wduplicated-branches)
set(KAIWA_WARN_PENDING_GCC_CXX)

# -Ofast, the release flag of the shells and the OCR layer, is deprecated
# from Clang 19, which says so for every file. That is about the build
# line rather than the code, so it stays a warning under KAIWA_WERROR.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  include(CheckCXXCompilerFlag)
  check_cxx_compiler_flag(-Wdeprecated-ofast KAIWA_CXX_HAS_WDEPRECATED_OFAST)
endif()

# Not the .rc files: windres is handed the target's compile options too.
function(_kaiwa_warn_options out set)
  set(_opts
    "$<${_kw_c_cxx}:${KAIWA_WARN_${set}}>"
    "$<$<COMPILE_LANGUAGE:CXX>:${KAIWA_WARN_${set}_CXX}>"
    "$<$<AND:${_kw_c_cxx},${_kw_clang}>:${KAIWA_WARN_${set}_CLANG}>"
    "$<$<AND:${_kw_c_cxx},${_kw_gcc}>:${KAIWA_WARN_${set}_GCC}>"
    "$<$<AND:$<COMPILE_LANGUAGE:CXX>,${_kw_gcc}>:${KAIWA_WARN_${set}_GCC_CXX}>")
  set(${out} "${_opts}" PARENT_SCOPE)
endfunction()

function(kaiwa_strict_warnings target)
  if(NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    return()
  endif()
  cmake_parse_arguments(A "" "" "VENDORED_SOURCES" ${ARGN})
  _kaiwa_warn_options(_opts CLEAN)
  if(KAIWA_STRICT_PENDING)
    _kaiwa_warn_options(_pending PENDING)
    list(APPEND _opts ${_pending})
  endif()
  if(KAIWA_WERROR)
    list(APPEND _opts "$<${_kw_c_cxx}:-Werror>")
    if(KAIWA_CXX_HAS_WDEPRECATED_OFAST)
      list(APPEND _opts "$<${_kw_c_cxx}:-Wno-error=deprecated-ofast>")
    endif()
  endif()
  target_compile_options(${target} PRIVATE ${_opts})
  if(A_VENDORED_SOURCES)
    set_source_files_properties(${A_VENDORED_SOURCES} TARGET_DIRECTORY ${target}
                                PROPERTIES COMPILE_OPTIONS -w)
  endif()
endfunction()

# kaiwa_vendored(<target>...): the targets' public include directories are
# system ones in whatever links them. The SYSTEM target property (CMake
# 3.25); on an older CMake it does nothing and their headers warn.
# Imported targets are system already.
function(kaiwa_vendored)
  foreach(_t IN LISTS ARGN)
    if(NOT TARGET ${_t})
      continue()
    endif()
    get_target_property(_real ${_t} ALIASED_TARGET)
    if(NOT _real)
      set(_real ${_t})
    endif()
    get_target_property(_imported ${_real} IMPORTED)
    if(NOT _imported)
      set_target_properties(${_real} PROPERTIES SYSTEM TRUE)
    endif()
  endforeach()
endfunction()
