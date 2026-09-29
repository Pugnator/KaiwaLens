# cmake/mecab.cmake
# Vendored MeCab 0.996 engine as a static library (issue #317).
#
# Only included when KAIWA_WITH_MECAB=ON. The source list is upstream's own
# Windows library list (Makefile.msvc.in: OBJ + libmecab.obj) — the CLI and
# dictionary tools are deliberately not vendored. See externals/mecab/README.md
# for the licence arm (BSD-3-Clause) and the single local patch.

set(MECAB_SRC_DIR ${CMAKE_SOURCE_DIR}/externals/mecab/src)

add_library(mecab_engine STATIC
  ${MECAB_SRC_DIR}/char_property.cpp
  ${MECAB_SRC_DIR}/connector.cpp
  ${MECAB_SRC_DIR}/context_id.cpp
  ${MECAB_SRC_DIR}/dictionary.cpp
  ${MECAB_SRC_DIR}/dictionary_compiler.cpp
  ${MECAB_SRC_DIR}/dictionary_generator.cpp
  ${MECAB_SRC_DIR}/dictionary_rewriter.cpp
  ${MECAB_SRC_DIR}/eval.cpp
  ${MECAB_SRC_DIR}/feature_index.cpp
  ${MECAB_SRC_DIR}/iconv_utils.cpp
  ${MECAB_SRC_DIR}/lbfgs.cpp
  ${MECAB_SRC_DIR}/learner.cpp
  ${MECAB_SRC_DIR}/learner_tagger.cpp
  ${MECAB_SRC_DIR}/libmecab.cpp
  ${MECAB_SRC_DIR}/nbest_generator.cpp
  ${MECAB_SRC_DIR}/param.cpp
  ${MECAB_SRC_DIR}/string_buffer.cpp
  ${MECAB_SRC_DIR}/tagger.cpp
  ${MECAB_SRC_DIR}/tokenizer.cpp
  ${MECAB_SRC_DIR}/utils.cpp
  ${MECAB_SRC_DIR}/viterbi.cpp
  ${MECAB_SRC_DIR}/writer.cpp
)

target_include_directories(mecab_engine PUBLIC ${MECAB_SRC_DIR})

# Mirrors Makefile.msvc.in, with three deliberate differences:
#   * MECAB_STATIC instead of DLL_EXPORT — static archive, not a DLL, and
#     dllexport here would republish the MeCab C API from kaiwa_core.dll
#     (the export table is explicit since #300);
#   * no UNICODE/_UNICODE — on MinGW, WPATH() passes narrow paths anyway
#     (common.h), and our own TUs are compiled without it;
#   * no HAVE_ICONV — on Windows MeCab's Iconv falls back to
#     MultiByteToWideChar (iconv_utils.cpp), so no libiconv dependency.
# MECAB_DEFAULT_RC points at a file that will not exist; the tokenizer always
# passes an explicit rcfile/dicdir, and MeCab only consults the default when
# none is given.
target_compile_definitions(mecab_engine PRIVATE
  MECAB_USE_THREAD
  HAVE_GETENV
  DIC_VERSION=102
  VERSION="0.996"
  PACKAGE="mecab"
  MECAB_DEFAULT_RC="mecabrc"
  # Without this, common.h defaults MECAB_DEFAULT_CHARSET to SHIFT-JIS on
  # Win32. The runtime reads the real charset from the dictionary header, but
  # every default-charset code path (params, unknown-dictionary handling)
  # should say UTF-8, which is what UniDic is.
  MECAB_USE_UTF8_ONLY
  # mecab.h includes <windows.h> bare; keep min/max from becoming macros.
  NOMINMAX
  # Autoconf-era feature test. Without it string_buffer.h has no exact
  # operator<< for unsigned long long — which size_t IS on Win64 — and every
  # `os_ << (size_t)…` in the engine becomes an ambiguous overload.
  HAVE_UNSIGNED_LONG_LONG_INT
  # GCC has __thread; with MECAB_STATIC the error channel uses the portable
  # thread-local buffer (see the libmecab.cpp patch) instead of DllMain TLS.
  HAVE_TLS_KEYWORD
)
if(WIN32)
  target_compile_definitions(mecab_engine PRIVATE HAVE_WINDOWS_H)
else()
  # What upstream's configure finds on Linux (spec 026 T034): the POSIX
  # headers, mmap for the dictionary, pthreads, GCC's atomics, and glibc's
  # iconv. UniDic is UTF-8 and MECAB_USE_UTF8_ONLY is set, so iconv only
  # ever converts UTF-8 to UTF-8; it is there because upstream's POSIX
  # paths expect it rather than a Windows fallback.
  target_compile_definitions(mecab_engine PRIVATE
    HAVE_UNISTD_H HAVE_SYS_TYPES_H HAVE_SYS_STAT_H HAVE_SYS_MMAN_H HAVE_FCNTL_H HAVE_STRING_H
    HAVE_DIRENT_H HAVE_STDINT_H HAVE_MMAP HAVE_PTHREAD_H HAVE_GCC_ATOMIC_OPS HAVE_ICONV
    # glibc's iconv() takes char **: autoconf's ICONV_CONST is empty there.
    ICONV_CONST=)
  find_package(Threads REQUIRED)
  target_link_libraries(mecab_engine PRIVATE Threads::Threads)
  # macOS's iconv is libiconv's, a library of its own rather than part of
  # libc; its iconv() takes char ** too, so ICONV_CONST stays empty (spec 028
  # T005).
  if(APPLE)
    target_link_libraries(mecab_engine PRIVATE iconv)
  endif()
endif()
target_compile_definitions(mecab_engine PUBLIC MECAB_STATIC)

# 2013-era C++: `register` throughout darts.h and viterbi.cpp, C++03 idioms
# everywhere. Compile the engine as C++14 — the last standard where all of it
# is well-formed — instead of patching 4 MB of frozen upstream to satisfy the
# C++23 mode the rest of the tree uses. The interface (mecab.h) is plain
# C/C++03 and is consumed from C++23 TUs without issue.
set_target_properties(mecab_engine PROPERTIES
  CXX_STANDARD 14
  CXX_STANDARD_REQUIRED ON
  POSITION_INDEPENDENT_CODE ON
)

if(NOT MSVC)
  # The engine is frozen upstream; warnings in it are noise we cannot act on.
  target_compile_options(mecab_engine PRIVATE -w)
endif()
