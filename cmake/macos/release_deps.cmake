# ─── The Mac release's own OpenSSL and libarchive (universal, static) ─────
#
# The developer build takes OpenSSL and libarchive from Homebrew, which
# builds them for the Mac it runs on: one architecture, that Mac's macOS.
# The release is one disk image for Apple Silicon and Intel, macOS 15 and
# later (owner, 2026-10-07), so it builds both itself, the way OpenCV is
# built (cmake/opencv_vendored.cmake): pinned source, a separate build,
# static libraries, cached under the build directory and skipped once
# there. Static, so nothing more goes into Contents/Frameworks.
#
# OpenSSL is curl's TLS, as on Windows and Linux (#383: TLS 1.3 for
# NINJAL). The 3.5 line is OpenSSL's long-term support; curl 8.15 predates
# 4.0. Its build is not CMake and builds one architecture at a time, so it
# is configured once per architecture and the two archives joined by lipo.
#
# libarchive unpacks the dictionaries: zip, tar.bz2 and gzip
# (corpus/unpacker.cc). It is built with zlib, bzip2 and iconv from the
# SDK, which are universal, and nothing else.
#
# Included only by a release configure (KAIWA_MACOS_RELEASE), after
# project() and before anything looks for OpenSSL or libarchive.

set(KAIWA_OPENSSL_VERSION "3.5.9")
# The release's own .sha256 file says the same.
set(KAIWA_OPENSSL_SHA256 "603f5602e2eef00d77fbd429d34dcd5822bb301757a1bc9cdb24c670f1eb859a")
set(KAIWA_LIBARCHIVE_VERSION "3.8.9")
# As downloaded over TLS from GitHub, 9118107 bytes (2026-10-07).
set(KAIWA_LIBARCHIVE_SHA256 "f5a6539059cf5e597dbeda37bfa4874b1e8dea063c8d93bf85a2b44af90a5bd4")

if(NOT CMAKE_OSX_DEPLOYMENT_TARGET OR NOT CMAKE_OSX_ARCHITECTURES)
  message(FATAL_ERROR "A Mac release names its architectures and macOS (the macos-release preset does)")
endif()

set(_rel_root "${CMAKE_BINARY_DIR}/vendored-release")
cmake_host_system_information(RESULT _rel_jobs QUERY NUMBER_OF_LOGICAL_CORES)

# Download and unpack @p url into ${_rel_root}/src, once.
function(_rel_fetch name url sha256 out_dir)
  set(_tarball "${_rel_root}/${name}.tar.gz")
  set(_src "${_rel_root}/src/${name}")
  if(NOT EXISTS "${_src}")
    message(STATUS "${name}: downloading")
    file(DOWNLOAD "${url}" "${_tarball}" EXPECTED_HASH "SHA256=${sha256}" INACTIVITY_TIMEOUT 60 STATUS _dl)
    list(GET _dl 0 _dl_code)
    if(NOT _dl_code EQUAL 0)
      list(GET _dl 1 _dl_msg)
      message(FATAL_ERROR "${name}: download failed: ${_dl_msg}")
    endif()
    file(ARCHIVE_EXTRACT INPUT "${_tarball}" DESTINATION "${_rel_root}/src")
  endif()
  set(${out_dir} "${_src}" PARENT_SCOPE)
endfunction()

function(_rel_run what log)
  execute_process(COMMAND ${ARGN} RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
  if(NOT _rc EQUAL 0)
    file(WRITE "${log}" "${_out}\n${_err}")
    message(FATAL_ERROR "${what} failed (${_rc}); output: ${log}")
  endif()
endfunction()

# ── OpenSSL ──────────────────────────────────────────────────────────────
set(_ssl_name "openssl-${KAIWA_OPENSSL_VERSION}")
set(_ssl_prefix "${_rel_root}/openssl")
set(_ssl_stamp "${_ssl_prefix}/kaiwa-stamp.txt")
set(_ssl_want "${KAIWA_OPENSSL_VERSION} ${CMAKE_OSX_ARCHITECTURES} ${CMAKE_OSX_DEPLOYMENT_TARGET}")
set(_ssl_have "")
if(EXISTS "${_ssl_stamp}")
  file(READ "${_ssl_stamp}" _ssl_have)
endif()
if(NOT _ssl_have STREQUAL _ssl_want)
  _rel_fetch(${_ssl_name} "https://github.com/openssl/openssl/releases/download/${_ssl_name}/${_ssl_name}.tar.gz"
             ${KAIWA_OPENSSL_SHA256} _ssl_src)
  file(REMOVE_RECURSE "${_ssl_prefix}")
  set(_ssl_parts)
  foreach(_arch IN LISTS CMAKE_OSX_ARCHITECTURES)
    # OpenSSL builds in its source tree: one copy per architecture.
    set(_tree "${_rel_root}/openssl-build-${_arch}")
    set(_part "${_rel_root}/openssl-${_arch}")
    file(REMOVE_RECURSE "${_tree}" "${_part}")
    file(COPY "${_ssl_src}/" DESTINATION "${_tree}")
    message(STATUS "OpenSSL ${KAIWA_OPENSSL_VERSION}: building for ${_arch} (a few minutes)")
    _rel_run("OpenSSL configure (${_arch})" "${_rel_root}/openssl-${_arch}-configure.log"
      ${CMAKE_COMMAND} -E env "CC=${CMAKE_C_COMPILER}"
      perl "${_tree}/Configure" darwin64-${_arch}-cc
        no-shared no-tests no-docs no-apps no-module
        "--prefix=${_part}" --libdir=lib --openssldir=/private/etc/ssl
        "-mmacosx-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET}"
      WORKING_DIRECTORY "${_tree}")
    _rel_run("OpenSSL build (${_arch})" "${_rel_root}/openssl-${_arch}-build.log"
      make -C "${_tree}" -j${_rel_jobs} build_libs)
    _rel_run("OpenSSL install (${_arch})" "${_rel_root}/openssl-${_arch}-install.log"
      make -C "${_tree}" install_dev)
    list(APPEND _ssl_parts "${_part}")
  endforeach()

  # One include tree: the generated headers must agree across
  # architectures, or one slice would be compiled against the other's.
  list(GET _ssl_parts 0 _ssl_first)
  foreach(_part IN LISTS _ssl_parts)
    execute_process(COMMAND diff -r "${_ssl_first}/include" "${_part}/include" RESULT_VARIABLE _same OUTPUT_QUIET)
    if(NOT _same EQUAL 0)
      message(FATAL_ERROR "OpenSSL's headers differ between ${_ssl_first} and ${_part}")
    endif()
  endforeach()
  file(MAKE_DIRECTORY "${_ssl_prefix}/lib")
  file(COPY "${_ssl_first}/include" DESTINATION "${_ssl_prefix}")
  foreach(_lib libssl.a libcrypto.a)
    set(_slices)
    foreach(_part IN LISTS _ssl_parts)
      list(APPEND _slices "${_part}/lib/${_lib}")
    endforeach()
    _rel_run("lipo ${_lib}" "${_rel_root}/lipo.log" lipo -create ${_slices} -output "${_ssl_prefix}/lib/${_lib}")
  endforeach()
  file(WRITE "${_ssl_stamp}" "${_ssl_want}")
endif()
set(OPENSSL_ROOT_DIR "${_ssl_prefix}" CACHE PATH "The release's own OpenSSL" FORCE)
set(OPENSSL_USE_STATIC_LIBS TRUE)
message(STATUS "OpenSSL: ${KAIWA_OPENSSL_VERSION}, static, ${CMAKE_OSX_ARCHITECTURES}, at ${_ssl_prefix}")

# ── libarchive ───────────────────────────────────────────────────────────
set(_arc_name "libarchive-${KAIWA_LIBARCHIVE_VERSION}")
set(_arc_prefix "${_rel_root}/libarchive")
set(_arc_stamp "${_arc_prefix}/kaiwa-stamp.txt")
set(_arc_want "${KAIWA_LIBARCHIVE_VERSION} ${CMAKE_OSX_ARCHITECTURES} ${CMAKE_OSX_DEPLOYMENT_TARGET}")
set(_arc_have "")
if(EXISTS "${_arc_stamp}")
  file(READ "${_arc_stamp}" _arc_have)
endif()
if(NOT _arc_have STREQUAL _arc_want)
  _rel_fetch(${_arc_name}
             "https://github.com/libarchive/libarchive/releases/download/v${KAIWA_LIBARCHIVE_VERSION}/${_arc_name}.tar.gz"
             ${KAIWA_LIBARCHIVE_SHA256} _arc_src)
  file(REMOVE_RECURSE "${_arc_prefix}" "${_rel_root}/libarchive-build")
  message(STATUS "libarchive ${KAIWA_LIBARCHIVE_VERSION}: building (zip, tar, bzip2, gzip)")
  # The lists go in through an initial cache: passed as -D through the
  # helper's argument list, "arm64;x86_64" split in two and libarchive
  # came out arm64 alone. Homebrew's libraries are this Mac's: none may be
  # found.
  file(WRITE "${_rel_root}/libarchive-cache.cmake"
       "set(CMAKE_OSX_ARCHITECTURES \"${CMAKE_OSX_ARCHITECTURES}\" CACHE STRING \"\")\n"
       "set(CMAKE_OSX_DEPLOYMENT_TARGET \"${CMAKE_OSX_DEPLOYMENT_TARGET}\" CACHE STRING \"\")\n"
       "set(CMAKE_IGNORE_PREFIX_PATH \"/opt/homebrew;/usr/local\" CACHE STRING \"\")\n")
  _rel_run("libarchive configure" "${_rel_root}/libarchive-configure.log"
    ${CMAKE_COMMAND} -C "${_rel_root}/libarchive-cache.cmake"
      -S "${_arc_src}" -B "${_rel_root}/libarchive-build" -G "${CMAKE_GENERATOR}"
      -DCMAKE_BUILD_TYPE=Release
      "-DCMAKE_INSTALL_PREFIX=${_arc_prefix}"
      "-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}"
      -DBUILD_SHARED_LIBS=OFF
      -DENABLE_ZLIB=ON -DENABLE_BZip2=ON -DENABLE_ICONV=ON
      -DENABLE_OPENSSL=OFF -DENABLE_MBEDTLS=OFF -DENABLE_NETTLE=OFF -DENABLE_CNG=OFF
      -DENABLE_LIBB2=OFF -DENABLE_LZ4=OFF -DENABLE_LZO=OFF -DENABLE_LZMA=OFF -DENABLE_ZSTD=OFF
      -DENABLE_LIBXML2=OFF -DENABLE_EXPAT=OFF -DENABLE_PCREPOSIX=OFF -DENABLE_PCRE2POSIX=OFF
      -DENABLE_LIBGCC=OFF -DENABLE_ACL=OFF -DENABLE_XATTR=OFF
      -DENABLE_TAR=OFF -DENABLE_CPIO=OFF -DENABLE_CAT=OFF -DENABLE_UNZIP=OFF
      -DENABLE_TEST=OFF -DENABLE_WERROR=OFF)
  _rel_run("libarchive build" "${_rel_root}/libarchive-build.log"
    ${CMAKE_COMMAND} --build "${_rel_root}/libarchive-build" --target install --parallel)
  file(WRITE "${_arc_stamp}" "${_arc_want}")
endif()
foreach(_arch IN LISTS CMAKE_OSX_ARCHITECTURES)
  execute_process(COMMAND lipo "${_arc_prefix}/lib/libarchive.a" -verify_arch ${_arch} RESULT_VARIABLE _has)
  if(NOT _has EQUAL 0)
    file(REMOVE "${_arc_stamp}")
    message(FATAL_ERROR "libarchive was built without ${_arch}: ${_arc_prefix}/lib/libarchive.a")
  endif()
endforeach()
find_library(_arc_lib NAMES libarchive.a archive_static PATHS "${_arc_prefix}/lib" NO_DEFAULT_PATH REQUIRED)
# FindLibArchive (src/kaiwa_core) takes these, and the target made here:
# a static libarchive also needs what it was built with.
set(LibArchive_INCLUDE_DIR "${_arc_prefix}/include" CACHE PATH "The release's own libarchive" FORCE)
set(LibArchive_LIBRARY "${_arc_lib}" CACHE FILEPATH "The release's own libarchive" FORCE)
add_library(LibArchive::LibArchive STATIC IMPORTED GLOBAL)
set_target_properties(LibArchive::LibArchive PROPERTIES
  IMPORTED_LOCATION "${_arc_lib}"
  INTERFACE_INCLUDE_DIRECTORIES "${_arc_prefix}/include"
  INTERFACE_LINK_LIBRARIES "z;bz2;iconv")
message(STATUS "libarchive: ${KAIWA_LIBARCHIVE_VERSION}, static, ${CMAKE_OSX_ARCHITECTURES}, at ${_arc_prefix}")
