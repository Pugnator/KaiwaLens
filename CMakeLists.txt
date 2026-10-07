cmake_minimum_required(VERSION 3.21)

# The Mac developer build runs on the macOS it is built on, and says so
# (owner, 2026-10-07). It bundles Homebrew's OpenSSL, zstd and libarchive,
# and Homebrew builds those for the Mac it runs on: claiming macOS 14 made
# the linker warn that they were built for 27, and an app that would not
# load below 27 said it ran on 14. A Mac release, when there is one, targets
# the two latest releases and builds those libraries itself. Before
# project(): the deployment target is read when the compiler is set up.
if(CMAKE_HOST_APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
  execute_process(COMMAND sw_vers -productVersion OUTPUT_VARIABLE _kaiwa_host_macos
                  OUTPUT_STRIP_TRAILING_WHITESPACE)
  string(REGEX MATCH "^[0-9]+" _kaiwa_host_macos_major "${_kaiwa_host_macos}")
  set(CMAKE_OSX_DEPLOYMENT_TARGET "${_kaiwa_host_macos_major}.0"
      CACHE STRING "The macOS the build runs on: this Mac's (developer build)")
endif()

project(KaiwaLens)

# macOS's platform services speak to AppKit in Objective-C++ (spec 028 R3).
# Enabled here: a language enabled in a subdirectory is missing when the
# build files are generated.
# OBJC too: with OBJCXX alone, CMake compiles GLFW's Cocoa .m files as
# Objective-C++, where they do not build.
if(APPLE)
  enable_language(OBJC OBJCXX)
endif()

# ─── Where the MinGW toolchain keeps its libraries ──────────────────────
#
# A GCC build gets its headers and import libraries from the compiler's own
# prefix - C:/msys64/ucrt64 for the UCRT64 toolchain. CMake does NOT work
# that out on its own when the cmake binary is the Windows one rather than
# MSYS2's, and that combination is how this project is built locally: the
# only cmake installed is C:/Program Files/CMake.
#
# The failure is quiet and confusing, because config-mode packages still
# work - nlohmann_json is found at C:/msys64/ucrt64/share/cmake - while
# module-mode ones do not. Asked to trace itself, CMake listed every
# directory it considered for archive.h; C:/msys64/ucrt64/bin was on the
# list because it is on PATH, and C:/msys64/ucrt64/include was never
# looked at once. So `find_package(LibArchive REQUIRED)` failed with
# libarchive sitting installed two directories away.
#
# Deriving the prefix from the compiler rather than hard-coding a path
# means this follows whichever toolchain is actually in use, and costs
# nothing when CMake would have found things anyway - the entry is only
# ever appended, never a replacement for a real search.
if(WIN32 AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  get_filename_component(KAIWA_TOOLCHAIN_BIN "${CMAKE_CXX_COMPILER}" DIRECTORY)
  get_filename_component(KAIWA_TOOLCHAIN_PREFIX "${KAIWA_TOOLCHAIN_BIN}" DIRECTORY)
  if(EXISTS "${KAIWA_TOOLCHAIN_PREFIX}/include")
    list(APPEND CMAKE_PREFIX_PATH "${KAIWA_TOOLCHAIN_PREFIX}")
    message(STATUS "Toolchain prefix on the search path: ${KAIWA_TOOLCHAIN_PREFIX}")
  endif()
endif()

# ─── The Mac release (owner, 2026-10-07) ─────────────────────────────────
#
# One disk image for Apple Silicon and Intel, macOS 15 and later: the
# macos-release preset. Homebrew's libraries are built for this Mac alone,
# so the release builds its own OpenSSL and libarchive, and finds nothing
# else of Homebrew's (the preset ignores its prefixes). nlohmann-json is
# headers only, so Homebrew's copy serves both architectures; it is named
# here because the prefix it lives in is ignored.
option(KAIWA_MACOS_RELEASE "Build the universal Mac release (cmake/macos/release_deps.cmake)" OFF)
if(APPLE AND KAIWA_MACOS_RELEASE)
  include(cmake/macos/release_deps.cmake)
  find_program(KAIWA_BREW brew PATHS /opt/homebrew/bin /usr/local/bin NO_DEFAULT_PATH)
  if(KAIWA_BREW AND NOT nlohmann_json_DIR)
    execute_process(COMMAND "${KAIWA_BREW}" --prefix nlohmann-json OUTPUT_VARIABLE _kaiwa_json_prefix
                    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    set(nlohmann_json_DIR "${_kaiwa_json_prefix}/share/cmake/nlohmann_json" CACHE PATH "Header-only JSON")
  endif()
endif()

# ─── Homebrew's keg-only packages on macOS (spec 028 T003) ──────────────
#
# OpenSSL 3 and libarchive are keg-only: Homebrew keeps them out of its
# prefix's include and lib so they cannot shadow the system's, and CMake
# then does not find them. A preset cannot run `brew --prefix`, so the
# configure asks Homebrew itself, and only for what was not named: an
# OPENSSL_ROOT_DIR given on the command line still wins. Not for the
# release, which builds its own.
if(APPLE AND NOT KAIWA_MACOS_RELEASE)
  find_program(KAIWA_BREW brew PATHS /opt/homebrew/bin /usr/local/bin)
  if(KAIWA_BREW)
    foreach(_kaiwa_keg openssl@3 libarchive)
      execute_process(COMMAND "${KAIWA_BREW}" --prefix ${_kaiwa_keg} OUTPUT_VARIABLE _kaiwa_keg_prefix
                      OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE _kaiwa_brew_result)
      if(_kaiwa_brew_result EQUAL 0 AND IS_DIRECTORY "${_kaiwa_keg_prefix}")
        list(APPEND CMAKE_PREFIX_PATH "${_kaiwa_keg_prefix}")
        if(_kaiwa_keg STREQUAL "openssl@3" AND NOT OPENSSL_ROOT_DIR)
          set(OPENSSL_ROOT_DIR "${_kaiwa_keg_prefix}")
        endif()
        message(STATUS "Homebrew ${_kaiwa_keg}: ${_kaiwa_keg_prefix}")
      endif()
    endforeach()
  endif()
endif()

# OpenGL is deprecated on macOS, and every use of it warns; the warnings
# would fail a -Werror build for an interface that still works (spec 028
# R4). Moving to Metal is a separate feature.
if(APPLE)
  add_compile_definitions(GL_SILENCE_DEPRECATION)
  # incbin warns that it breaks bitcode, which only an App Store upload
  # uses; the developer build is never uploaded (spec 028 FR-016).
  add_compile_definitions(INCBIN_SILENCE_BITCODE_WARNING)
endif()

# The folder a binary finds its shipped libraries in: its own. ELF says so
# with $ORIGIN, Mach-O with @loader_path (spec 028 T006).
if(APPLE)
  set(KAIWA_RPATH_SELF "@loader_path")
else()
  set(KAIWA_RPATH_SELF "$ORIGIN")
endif()

# ─── ccache, when the machine has one ───────────────────────────────────
#
# Compilation is ~58% our own code and the tree rebuilds it constantly:
# switching a branch, touching a widely-included header, or reconfiguring
# all cost a full pass. ccache makes the second and later passes nearly
# free without changing a single thing about how the build is structured,
# which is why it comes before the remaining de-duplication work in
# specs/020-dependency-diet.
#
# Auto-detected and off when absent, so a fresh checkout on a machine
# without it behaves exactly as before. KAIWA_USE_CCACHE=OFF opts out -
# useful when measuring real compile times, where a cache would lie.
option(KAIWA_USE_CCACHE "Use ccache to speed up rebuilds when available" ON)
# Per-call-site timing. ON by default since 2026-09-25 (owner's decision,
# #380): a recorded call costs about 110 ns and no lock, so every build -
# the shipped one included - writes metrics.txt / metrics.csv beside
# log.txt at exit. (The tray's "Write profile now" left the menu on
# 2026-09-29: a developer's tool, not a learner's.) Nothing defined PROFILER_ENABLED before #380, so 663
# RECORD_CALL() sites had produced no data for the life of the project.
option(KAIWA_PROFILING "Record per-call-site timing (RECORD_CALL)" ON)
if(KAIWA_USE_CCACHE)
  find_program(KAIWA_CCACHE_PROGRAM ccache)
  if(KAIWA_CCACHE_PROGRAM)
    set(CMAKE_C_COMPILER_LAUNCHER "${KAIWA_CCACHE_PROGRAM}")
    set(CMAKE_CXX_COMPILER_LAUNCHER "${KAIWA_CCACHE_PROGRAM}")
    message(STATUS "ccache: ${KAIWA_CCACHE_PROGRAM}")
  else()
    message(STATUS "ccache: not found, compiling without it")
  endif()
endif()

include(ExternalProject)
include(cmake/objdump.cmake)
include(cmake/cppcheck.cmake)
include(cmake/embedded_assets.cmake)
include(cmake/KaiwaLanguages.cmake)
include(cmake/embedded_icons.cmake)
include(cmake/deb.cmake)
include(cmake/macos/bundle.cmake)
include(cmake/strict_warnings.cmake)
include(cmake/imgui_test_engine.cmake)
include(cmake/windows_manifest.cmake)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/lib)

# Release by default, but only as a DEFAULT (#297).
#
# This was an unconditional FORCE, which overrides -DCMAKE_BUILD_TYPE on the
# command line — silently, since CMake does not warn when a cache FORCE
# discards what you asked for. Debug was therefore unreachable, and with it
# every Debug-gated feature: the -fprofile-arcs/-ftest-coverage flags in
# kaiwa_core and kaiwa_cli have not run since someone last edited this line by
# hand. The stale .gcno files in build/ are dated months back and their objects
# have long been rebuilt as Release, which is what made the instrumentation
# look live.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Build type (Release, Debug, RelWithDebInfo, MinSizeRel)" FORCE)
endif()

set(CMAKE_USE_RELATIVE_PATHS ON)

set(BasicSettingsFile ${CMAKE_CURRENT_SOURCE_DIR}/src/kaiwa_core/cpp/settings/basic_settings.yml)

# The changelog is shown in the application after an update, so it is
# compiled into the binary. `.incbin` resolves from the build root on the
# GCC build (cmake/embedded_assets.cmake explains why), so put a copy there.
# COPYONLY, and through configure_file so that editing the notes re-runs
# CMake rather than silently shipping yesterday's text.
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/RELEASE-NOTES.md ${CMAKE_BINARY_DIR}/RELEASE-NOTES.md COPYONLY)

# Re-running CMake refreshes the copy, but GCC's dependency scan does not
# see `.incbin`: nothing recompiled release_notes.cc, and a notes-only
# change linked yesterday's text. Each target that compiles it names the
# copy as its dependency, as the language files do.
function(kaiwa_embed_release_notes target)
  set_source_files_properties("${CMAKE_SOURCE_DIR}/src/kaiwa_app/release_notes.cc" TARGET_DIRECTORY ${target}
                              PROPERTIES OBJECT_DEPENDS "${CMAKE_BINARY_DIR}/RELEASE-NOTES.md")
endfunction()

# The tour's mock set (spec 031 T002) the same way: compiled in, so the tour
# has its words before any download; copied to the build root, where the
# assembler resolves `.incbin`, and named as the loader's dependency so an
# edit to the words rebuilds it.
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/src/kaiwa_app/tour/tour_mock.yml ${CMAKE_BINARY_DIR}/tour_mock.yml COPYONLY)
function(kaiwa_embed_tour_mock target)
  set_source_files_properties("${CMAKE_SOURCE_DIR}/src/kaiwa_app/tour/tour_mock.cc" TARGET_DIRECTORY ${target}
                              PROPERTIES OBJECT_DEPENDS "${CMAKE_BINARY_DIR}/tour_mock.yml")
  # yaml-cpp is the core's private library; the tour links its own copy (it
  # keeps no state, so two copies in one process are harmless).
  target_link_libraries(${target} PUBLIC yaml-cpp)
endfunction()

# The same blind spot for the fonts app_fonts.cc embeds: a rebuilt
# fonts/KaiwaFallback-Regular.ttf (tools/build_fallback_font.py) would
# otherwise link yesterday's font. The copies INCBIN reads are the Fonts
# target's, so each target also waits for it.
function(kaiwa_embed_fonts target)
  set_source_files_properties("${CMAKE_SOURCE_DIR}/src/kaiwa_app/app_fonts.cc" TARGET_DIRECTORY ${target}
                              PROPERTIES OBJECT_DEPENDS
                              "${CMAKE_SOURCE_DIR}/fonts/NotoSansJP-Regular.ttf;${CMAKE_SOURCE_DIR}/fonts/KaiwaFallback-Regular.ttf")
  add_dependencies(${target} Fonts)
endfunction()

set(KAIWA_VERSION_FILE ${CMAKE_CURRENT_SOURCE_DIR}/src/kaiwa_core/VERSION.txt)
if(NOT EXISTS ${KAIWA_VERSION_FILE})
  message(FATAL_ERROR "Kaiwa version file not found: ${KAIWA_VERSION_FILE}")
endif()

file(STRINGS "${KAIWA_VERSION_FILE}" KAIWA_VERSION_RAW LIMIT_COUNT 1)
string(STRIP "${KAIWA_VERSION_RAW}" KAIWA_VERSION_RAW)

# VERSION.txt contains "major.minor" (e.g. "0.70"); the third part is the
# build number, below.
string(REPLACE "." ";" _kaiwa_version_parts "${KAIWA_VERSION_RAW}")
list(LENGTH _kaiwa_version_parts _kaiwa_version_part_count)

list(GET _kaiwa_version_parts 0 KAIWA_VERSION_MAJOR)
if(_kaiwa_version_part_count GREATER 1)
  list(GET _kaiwa_version_parts 1 KAIWA_VERSION_MINOR)
else()
  set(KAIWA_VERSION_MINOR 0)
endif()

# Build number, in order of precedence:
#   1. -DKAIWA_BUILD_NUMBER=<n> - release_upload.cmd passes the number it has
#      just tagged; CI passes its run number.
#   2. The highest git tag v<major>.<minor>.<n>: the last released build.
#      Every release is such a tag on the commit it was built from, and the
#      numbers only go up (tools/build_number.py).
#   3. 99999, for a tree with neither (no git, or no tag yet) - a custom
#      build. Deliberately ABOVE any number a release will reach, so a
#      custom build always outranks the published one. With 0 it ranked
#      below every release, so the updater offered to "upgrade" a freshly
#      built binary to an older official build, and 0.40.0 in a bug report
#      was indistinguishable from the first CI build of 0.40. A number
#      nobody can reach by counting says "not a release" on sight.
if(NOT DEFINED KAIWA_BUILD_NUMBER)
  find_package(Git QUIET)
  if(GIT_FOUND AND IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/.git")
    execute_process(
      COMMAND "${GIT_EXECUTABLE}" -C "${CMAKE_CURRENT_SOURCE_DIR}" tag --list
              "v${KAIWA_VERSION_MAJOR}.${KAIWA_VERSION_MINOR}.*"
      OUTPUT_VARIABLE _kaiwa_tags
      OUTPUT_STRIP_TRAILING_WHITESPACE
      ERROR_QUIET
      RESULT_VARIABLE _kaiwa_tags_rc)
    if(_kaiwa_tags_rc EQUAL 0 AND _kaiwa_tags)
      string(REPLACE "\n" ";" _kaiwa_tags "${_kaiwa_tags}")
      foreach(_kaiwa_tag IN LISTS _kaiwa_tags)
        if(_kaiwa_tag MATCHES "^v${KAIWA_VERSION_MAJOR}\\.${KAIWA_VERSION_MINOR}\\.([0-9]+)$")
          if(NOT DEFINED KAIWA_BUILD_NUMBER)
            set(KAIWA_BUILD_NUMBER ${CMAKE_MATCH_1})
          elseif(CMAKE_MATCH_1 GREATER KAIWA_BUILD_NUMBER)
            set(KAIWA_BUILD_NUMBER ${CMAKE_MATCH_1})
          endif()
        endif()
      endforeach()
    endif()
    # A new tag configures again, so the version follows it.
    foreach(_kaiwa_refs "${CMAKE_CURRENT_SOURCE_DIR}/.git/refs/tags" "${CMAKE_CURRENT_SOURCE_DIR}/.git/packed-refs")
      if(EXISTS "${_kaiwa_refs}")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_kaiwa_refs}")
      endif()
    endforeach()
  endif()
endif()
if(NOT KAIWA_BUILD_NUMBER MATCHES "^[0-9]+$")
  set(KAIWA_BUILD_NUMBER 99999)
endif()
message(STATUS "Build number: ${KAIWA_BUILD_NUMBER}")
set(KAIWA_VERSION_PATCH ${KAIWA_BUILD_NUMBER})
set(KAIWA_VERSION_BUILD 0)

set(KAIWA_VERSION "${KAIWA_VERSION_MAJOR}.${KAIWA_VERSION_MINOR}.${KAIWA_VERSION_PATCH}" CACHE STRING "KaiwaLens version" FORCE)

set(KAIWA_VERSION_MAJOR ${KAIWA_VERSION_MAJOR} CACHE INTERNAL "KaiwaLens version (major)")
set(KAIWA_VERSION_MINOR ${KAIWA_VERSION_MINOR} CACHE INTERNAL "KaiwaLens version (minor)")
set(KAIWA_VERSION_PATCH ${KAIWA_VERSION_PATCH} CACHE INTERNAL "KaiwaLens version (patch)")
set(KAIWA_VERSION_BUILD ${KAIWA_VERSION_BUILD} CACHE INTERNAL "KaiwaLens version (build)")
set(KAIWA_VERSION_STRING4 "${KAIWA_VERSION_MAJOR}.${KAIWA_VERSION_MINOR}.${KAIWA_VERSION_PATCH}.${KAIWA_VERSION_BUILD}" CACHE INTERNAL "KaiwaLens 4-part version string")

if(NOT TARGET KaiwaVersion)
  add_library(KaiwaVersion INTERFACE)
  target_compile_definitions(KaiwaVersion INTERFACE
    KAIWA_VERSION="${KAIWA_VERSION}"
    KAIWA_VERSION_MAJOR=${KAIWA_VERSION_MAJOR}
    KAIWA_VERSION_MINOR=${KAIWA_VERSION_MINOR}
    KAIWA_VERSION_PATCH=${KAIWA_VERSION_PATCH}
    KAIWA_VERSION_BUILD=${KAIWA_VERSION_BUILD}
    KAIWA_VERSION_STRING4="${KAIWA_VERSION_STRING4}"
  )
endif()

set(KAIWA_LENS_WITH_KAIWALIB ON CACHE BOOL "Build the project itself")
set(KAIWA_LENS_WITH_CMDTOOL ON CACHE BOOL "Commandline interface for kaiwa_core")

set(KAIWA_LENS_WITH_TESTS ON CACHE BOOL "Build tests for kaiwa_core.dll")

# Desktop Linux builds both applications too (spec 026 R13). The OCR
# stack follows there with T033-T035; until then a Linux configure finds
# no OpenCV and builds KaiwaLens without OCR, saying so. macOS builds them
# as a developer build, not a release (spec 028).
if(WIN32 OR APPLE OR (UNIX AND NOT ANDROID))
  set(KAIWA_DESKTOP ON)
  set(KAIWA_LENS_WITH_APP ON CACHE BOOL "Build the application for kaiwa_core")
  set(KAIWA_WITH_PADDLEOCR ON CACHE BOOL "Build with PaddleOCR native inference (ONNX Runtime)")
  # Static OpenCV from source: what ships on both systems (see the Windows
  # notes below, and cmake/opencv_vendored.cmake).
  option(KAIWA_VENDOR_OPENCV "Build OpenCV from source (static) rather than using a system package" ON)
else()
  set(KAIWA_DESKTOP OFF)
endif()

if(WIN32)
  set(KAIWA_LENS_WITH_INSTALLER ON CACHE BOOL "Build the Windows installer for the project")
  # Build OpenCV from source instead of taking it from the MSYS2 prefix.
  # OFF by default: the prefix build is seconds, this one is minutes, and
  # a dev box that already has a working OpenCV should not pay that on
  # every fresh checkout. Turn it ON for a build that owes the prefix
  # nothing - reproducible, statically linked, no DLL set to ship (#330).
  # ON since the vendored build got CI coverage. It is what ships: no
  # OpenCV or codec DLLs in the payload, no MSYS2 prefix coupling, no
  # version-suffixed DLL names to keep globbing, and a pinned source
  # tarball instead of whatever the runner resolved that day.
  #
  # Measured: 58 DLLs / 78.9 MB becomes 26 / 36.5 MB while kaiwa_app.exe
  # grows 7.9 -> 30.6 MB, so -19.8 MB net across both apps. The game
  # gains most - it links no OCR, yet both installers glob build/bin for
  # DLLs, so it has been shipping the whole codec chain for nothing.
  #
  # OFF still works and is covered by CI; it is the faster build for a
  # dev box that already has the MSYS2 package.
  # KAIWA_WITH_PADDLEOCR is a preference: a developer box without OpenCV 4
  # degrades to a build with OCR compiled out rather than failing. That is
  # wrong for a release, where OCR is the product — so a release asks for it
  # as a requirement and the missing-OpenCV path becomes fatal (#294).
  set(KAIWA_REQUIRE_OCR OFF CACHE BOOL "Fail configuration if OCR cannot be built (release builds)")
endif()

if(WIN32)
  add_definitions("-D_WIN32_WINNT_VISTA=0x0600")
  add_definitions("-D_WIN32_WINNT_WIN7=0x0601")
  add_definitions("-D_WIN32_WINNT_WIN8=0x0602")
  add_definitions("-D_WIN32_WINNT_WIN10=0x0A00")  
  add_definitions("-D_CRT_SECURE_NO_WARNINGS")
  add_definitions("-D_CRT_NONSTDC_NO_DEPRECATE")
  # windows.h defines min and max as macros unless told not to, and then any
  # std::max(a, b) in a translation unit that reached windows.h - directly or
  # through a header - fails to compile. The codebase already writes
  # (std::max)(a, b) in 103 places to dodge this; that is a workaround for a
  # define we can simply set, and it only ever protected the files somebody
  # remembered. Set once, here, for every toolchain: MinGW's headers define
  # the macros too, so this is not an MSVC-only concern (#381).
  add_definitions("-DNOMINMAX")
endif()

if(MSVC)
  # The sources are UTF-8 and full of Japanese: kana tables, the pitch-accent
  # small-kana set, the iteration marks furigana treats as kana. MSVC reads
  # source as the system codepage unless told otherwise, so a char32_t literal
  # like U'ぁ' arrives as three bytes and fails with
  #   error C2015: too many characters in constant
  # - a message that describes a valid literal as if it were malformed.
  # /utf-8 sets both the source and execution charset. GCC has assumed UTF-8
  # all along, which is why this never needed saying before.
  add_compile_options("/utf-8")
endif()

set(LUA_URL "https://www.lua.org/ftp/lua-5.4.8.tar.gz")
set(LUA_SOURCE_DIR ${CMAKE_BINARY_DIR}/externals/lua/src)

set(LUA_INCLUDE_DIR ${LUA_SOURCE_DIR})
set(LUA_LIB_DIR ${LUA_SOURCE_DIR})

# Fetch and extract only. Lua is COMPILED by cmake/lua.cmake, as an ordinary
# CMake target, on every toolchain (#381).
#
# What used to be here was a per-toolchain BUILD_COMMAND, and each arm
# depended on something outside CMake. The MSVC one ran msvcbuild.bat, which
# the Lua 5.4.8 tarball has not shipped for years: configure succeeded and the
# link then failed with no lua54.lib, so it read as MSVC support while being
# dead code. The MinGW one shelled out to `make`, which is one more thing a
# fresh checkout can be missing for no good reason.
ExternalProject_Add(LuaCompiler
    URL ${LUA_URL}
    # Pinned because the download was unverified and it showed. An MSVC build
    # on 2026-09-08 got a 515-byte HTML error page instead of the 374332-byte
    # tarball, kept it, and failed several steps later with "Unrecognized
    # archive format" - which names the symptom and hides the cause. With no
    # hash, anything a network or a mirror hands back is accepted; the failure
    # mode above is the benign version of that.
    #
    # Provenance, stated because it is weaker than it looks: lua.org publishes
    # a sha256 only for the CURRENT release (5.5.1 at the time of writing), so
    # this is not an upstream-published checksum for 5.4.8. It is two
    # independent downloads, hours apart, agreeing - and every later build
    # checking against that. Replace it with an upstream figure if one appears.
    URL_HASH SHA256=4f18ddae154e793e46eeab727c59ef1c0c0c2b744e7b94219710d76f530629ae
    SOURCE_DIR ${CMAKE_BINARY_DIR}/externals/lua
    CONFIGURE_COMMAND ""
    BUILD_COMMAND ""
    BUILD_ALWAYS false
    BUILD_IN_SOURCE true
    DOWNLOAD_EXTRACT_TIMESTAMP true
    INSTALL_COMMAND ${CMAKE_COMMAND} -E echo "Skipping install step."
    EXCLUDE_FROM_ALL TRUE
)

include(cmake/lua.cmake)
message(STATUS "Lua sources at '${LUA_SOURCE_DIR}'")

# The Windows API level every target compiles against.
#
# This was -D_WIN32_WINNT=0x0501 - Windows XP - which contradicted both the
# documented runtime (x64 Windows 10+) and the code: src/kaiwa_app/main.cc
# used to #undef and redefine it to 0x0600 before including Windows.h,
# precisely because the global was too low. Declaring XP also hides
# everything newer, so any modern API had to be reached for by hand.
# 0x0A00 is Windows 10, which is what we actually ship to.
#
# BOOST_ALL_NO_LIB and _WINSOCK_DEPRECATED_NO_WARNINGS were removed with the
# web server: they existed for asio/Crow, no first-party code uses Boost or
# winsock, and asio's remaining defines are already on the targets that
# include it (#293).
#
# Windows only (spec 026): on Linux it is not harmless. curl's easy_lock.h
# tests _WIN32_WINNT, not _WIN32, and chose SRWLOCK - the first error the
# Linux CI job ever reported.
if(WIN32)
  add_definitions(-D_WIN32_WINNT=0x0A00)
endif()

set(LIBXML2_WITH_LZMA OFF)
set(LIBXML2_WITH_ZLIB OFF)
set(LIBXML2_WITH_ICONV OFF)
set(LIBXML2_WITH_TESTS OFF)
set(LIBXML2_WITH_PYTHON OFF)
set(LIBXML2_WITH_PROGRAMS OFF)
set(LIBXML2_WITH_THREADS ON)
set(LIBXML2_WITH_THREAD_ALLOC OFF)
set(LIBXML2_WITH_TREE ON)
add_subdirectory(externals/libxml2)

set(SQLITECPP_BUILD_EXAMPLES OFF)
set(SQLITECPP_BUILD_TESTS OFF)
set(SQLITECPP_INTERNAL_SQLITE ON)
set(SQLITECPP_RUN_CPPCHECK OFF CACHE BOOL "" FORCE)
set(SQLITECPP_RUN_CPPLINT OFF CACHE BOOL "" FORCE)
add_subdirectory(externals/SQLiteCpp)

add_subdirectory(externals/rapidcsv)

find_package(OpenSSL REQUIRED)
# Header-only JSON for the shells and the tests that compile shell sources
# (kaiwa_app.hh includes it). Both toolchains ship a CMake config - MSYS2 in
# share/cmake/nlohmann_json, vcpkg in share/nlohmann_json - so finding it is
# the portable route; the GCC build only ever compiled because MSYS2's include
# directory is on the compiler's default search path. Moved here from
# kaiwa_core, which no longer uses it (#394).
find_package(nlohmann_json CONFIG REQUIRED)

if(NOT OPENSSL_FOUND)
    message(FATAL_ERROR "OpenSSL not found. Please install OpenSSL and set OPENSSL_ROOT_DIR.")
endif()

message(STATUS "OpenSSL Include Dir: ${OPENSSL_INCLUDE_DIR}")
message(STATUS "OpenSSL Libraries: ${OPENSSL_LIBRARIES}")
set(BUILD_CURL_EXE OFF)
set(PICKY_COMPILER OFF)
set(BUILD_TESTING OFF)
set(CURL_USE_LIBPSL OFF)
set(CURL_DISABLE_DICT ON)
set(CURL_DISABLE_FILE ON)
set(CURL_DISABLE_FTP OFF)
set(CURL_DISABLE_GOPHER ON)
set(CURL_DISABLE_IMAP ON)
set(CURL_DISABLE_LDAP ON)
set(CURL_DISABLE_LDAPS ON)
set(CURL_DISABLE_MQTT ON)
set(CURL_DISABLE_POP3 ON)
set(CURL_DISABLE_IPFS ON)
set(CURL_DISABLE_RTSP ON)
set(CURL_DISABLE_SMB ON)
set(CURL_DISABLE_SMTP ON)
set(CURL_DISABLE_TELNET ON)
set(CURL_DISABLE_TFTP ON)
set(CURL_DISABLE_WEBSOCKETS ON)
set(CURL_TARGET_WINDOWS_VERSION 0x0A00 CACHE STRING "Target Windows version for Curl")
set(CMAKE_USE_OPENSSL ON)
# TLS through Windows' own stack (Schannel), not a bundled OpenSSL.
#
# Two things fall away with it. The obvious one is 6.2 MB: libcrypto and
# libssl were the only OpenSSL consumers in the tree, pulled in by curl
# alone. The better one is a defect class - see curl_tls.hh and #374.
# OpenSSL has no default trust store on Windows, so certificate
# verification only worked where a ca-bundle.crt happened to exist, which
# on a dev box meant MSYS2's and on a user's machine meant nowhere.
# Schannel verifies against the Windows certificate store: always
# present, always current, nothing to ship and nothing to find.
#
# Kept in mind and checked: nothing here needs TLS 1.3-only servers, and
# the one ftp:// source (JMdict from edrdg.org) is not TLS at all.
#
# ── That last sentence expired (#383, 2026-09-06) ──────────────────────
#
# NINJAL, which hosts UniDic, now serves TLS 1.3 ONLY: it answers a TLS 1.2
# hello with a protocol-version alert. Schannel on Windows 10 has no TLS 1.3
# at all — it arrived in Windows 11 — so that download could not succeed at
# any retry count, and the five-attempt ladder was five identical failures.
# Measured the same day, same machine, same URL: OpenSSL gets HTTP 200;
# Schannel cannot open the connection.
#
# So curl is built against OpenSSL again on Windows. The reason Schannel was
# chosen is preserved rather than thrown away: curl_tls.hh asks for
# CURLSSLOPT_NATIVE_CA first, and OpenSSL 3.2+ honours it by reading the
# Windows certificate store, so there is still no ca-bundle.crt to ship.
#
# The difference is that trust is now a runtime REQUEST rather than a
# property of the backend, and the defect class described above — verifying
# only where a bundle happened to exist — is therefore back within reach.
# KAIWA_TLS_NATIVE_ONLY=1 disables every file fallback so that request can
# be tested on a machine that has the MSYS2 bundle. Exercise it before a
# release; a green download on a development box proves nothing on its own.
set(CURL_USE_OPENSSL ON CACHE BOOL "Enable OpenSSL for SSL/TLS" FORCE)
if(WIN32)
  set(CURL_USE_SCHANNEL OFF CACHE BOOL "Use Windows Schannel for SSL/TLS" FORCE)
endif()
set(CURL_SSL_BACKENDS "openssl" CACHE STRING "SSL backends to enable" FORCE)
# macOS 27's SDK declares pipe2, introduced in 27.0. curl's
# check_function_exists only links, so it finds it, and the build then
# rejects the call: the deployment target is older, and an unguarded
# newer function is an error (-Werror=unguarded-availability-new). The
# first Apple Silicon build stopped there (2026-10-07). Answered before
# curl asks, curl uses pipe(), which every supported macOS has.
if(APPLE)
  set(HAVE_PIPE2 0 CACHE INTERNAL "pipe2 is macOS 27+; the deployment target is older")
endif()
add_subdirectory(externals/curl)
set(YAML_CPP_BUILD_TOOLS OFF CACHE BOOL "Disable yaml-cpp helper executables" FORCE)
set(YAML_CPP_BUILD_TESTS OFF CACHE BOOL "Disable yaml-cpp tests" FORCE)
add_subdirectory(externals/yaml-cpp)

# FreeType, for ImGui's FreeType font loader (spec 025 T051): stb_truetype
# does not hint, and small Japanese - ruby, the strip, popups over small
# on-screen text - drew with softer edges than a browser's (solid edge
# pixels 17% vs 24% at 13 px). Built from the pinned submodule (2.14.3),
# statically, with every optional dependency off - no zlib, bzip2, png,
# HarfBuzz or Brotli, which only serve compressed, bitmap-colour or shaped
# fonts the app does not load - so nothing else is linked or shipped.
# Licence: FreeType License (FTL), credited in THIRD-PARTY-NOTICES.md.
set(FT_DISABLE_ZLIB ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BZIP2 ON CACHE BOOL "" FORCE)
set(FT_DISABLE_PNG ON CACHE BOOL "" FORCE)
set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BROTLI ON CACHE BOOL "" FORCE)
set(SKIP_INSTALL_ALL ON CACHE BOOL "" FORCE)
set(_kaiwa_shared_libs "${BUILD_SHARED_LIBS}")
set(BUILD_SHARED_LIBS OFF)
add_subdirectory(externals/freetype EXCLUDE_FROM_ALL)
set(BUILD_SHARED_LIBS "${_kaiwa_shared_libs}")
set_target_properties(freetype PROPERTIES POSITION_INDEPENDENT_CODE ON)


#add_subdirectory(kaiwa_core/lua)
add_subdirectory(dicts)
add_subdirectory(fonts)

# TinyLog as its DLL, and only that. Linked statically, kaiwa_core.dll and
# each executable carried a logger of their own, all appending to one
# log.txt: lines from the two overwrote each other mid-line, and a level or
# rotation set in one module did not reach the other. The DLL holds the one
# logger every module shares; the pre-0.2 target name tinyLog, which
# everything here links, then resolves to it.
set(TINYLOG_BUILD_SHARED ON CACHE BOOL "TinyLog as a DLL shared by every module" FORCE)
set(TINYLOG_BUILD_STATIC OFF CACHE BOOL "No static TinyLog: one copy per module is the bug" FORCE)
add_subdirectory(externals/logger)

# PaddleOCR native inference via ONNX Runtime.
# Models are pre-converted ONNX release assets (cmake/ppocr_models.cmake);
# the build-time protobuf+paddle2onnx converter is gone — regeneration is
# documented in tools/convert_ppocrv5_models.sh.
if(KAIWA_WITH_PADDLEOCR AND KAIWA_DESKTOP)
  include(cmake/onnxruntime.cmake)
  include(cmake/ppocr_models.cmake)
  # onnxruntime.dll is MSVC-built and pulls in the MSVC runtime, which a clean
  # Windows machine does not have. Bundle it or the installed app will not
  # start anywhere but a developer box (#311).
  if(WIN32)
    include(cmake/vcruntime.cmake)
    kaiwa_bundle_vcruntime()
  endif()
  # OpenCV is set up HERE, before anything that consumes it: the app's own
  # list file and the smoke-test target both look for OpenCV, and a
  # find_package running before the vendored targets exist silently wins
  # with the prefix copy.
  if(KAIWA_VENDOR_OPENCV)
    include(cmake/opencv_vendored.cmake)
  endif()
endif()

# ImWchar is 32-bit everywhere imgui.h is seen (spec 025 R12): the bundled
# font has 655 kanji beyond U+FFFF (U+20B9F among them) that a 16-bit
# ImWchar cannot name, so they could not be drawn at all. Global, not per
# target: two translation units disagreeing on sizeof(ImWchar) is an ODR
# break, and the UI host compiles its own imgui beside the shared one.
# Set here rather than in the vendored imconfig.h, which is upstream's.
add_compile_definitions(IMGUI_USE_WCHAR32)
# And FreeType as ImGui's font loader, everywhere, for the same reason:
# imgui_draw.cpp picks its default loader by this macro, and every
# translation unit must agree which one it is (spec 025 T051).
add_compile_definitions(IMGUI_ENABLE_FREETYPE)


if (KAIWA_LENS_WITH_KAIWALIB)
  add_subdirectory(src/kaiwa_core)
endif()

# The platform boundary (spec 026): the OS services both applications use,
# and the portable rules cpp_tests checks. Before tests/ and the apps, which
# link it.
add_subdirectory(src/kaiwa_platform)

if(KAIWA_LENS_WITH_TESTS)
  # enable_testing() must run in the ROOT scope, not only inside tests/ (#321).
  #
  # CMake writes a CTestTestfile.cmake for the directory that enabled testing
  # and for its children — never for its parents. With the call living only in
  # tests/CMakeLists.txt the build tree got build/tests/CTestTestfile.cmake and
  # no top-level one, so `ctest` in the build directory answered
  # "No tests were found!!!" while six suites sat one level down. That reads as
  # "this project has no tests" rather than "you are in the wrong directory",
  # and any CI or hook wired to ctest at the root would have passed while
  # running nothing.
  enable_testing()
  add_subdirectory(tests)
  target_include_directories(KaiwaCPP_tests PUBLIC
    src/kaiwa_core/include
    src/kaiwa_core/include/dicts
    src/kaiwa_core/cpp)
  target_include_directories(KaiwaCPP_tests SYSTEM PUBLIC
    externals
    ${LUA_INCLUDE_DIR}
    externals/logger)

  # Coverage reporting for the instrumented Debug build (issue #297).
  include(cmake/coverage.cmake)
endif()

if(KAIWA_LENS_WITH_INSTALLER)
  # Stamp the Inno Setup script with the current version
  set(KAIWA_ISS_VERSION "${KAIWA_VERSION_MAJOR}.${KAIWA_VERSION_MINOR}.${KAIWA_VERSION_PATCH}")
  configure_file(
    "${CMAKE_SOURCE_DIR}/installer/kaiwa.iss.in"
    "${CMAKE_BINARY_DIR}/kaiwa.iss"
    @ONLY
  )
  # The generated script lives in the build dir and references kaiwa.ico with a
  # relative path (SetupIconFile + [Files]). Copy the icon next to it.
  configure_file(
    "${CMAKE_SOURCE_DIR}/installer/kaiwa.ico"
    "${CMAKE_BINARY_DIR}/kaiwa.ico"
    COPYONLY
  )
  set(INNO_SETUP_SCRIPT_PATH "${CMAKE_BINARY_DIR}/kaiwa.iss")
  add_custom_target(BuildInstaller 
                    COMMAND ISCC.exe ${INNO_SETUP_SCRIPT_PATH}
                    COMMENT "Building the installer using Inno Setup..."
  )
  add_dependencies(BuildInstaller KAIWA_CORE)
  if(KAIWA_LENS_WITH_CMDTOOL)
    add_dependencies(BuildInstaller KAIWA_CLI)
  endif()
  if(KAIWA_LENS_WITH_APP)
    add_dependencies(BuildInstaller KAIWA_APP)
  endif()
endif()

# ─── CA bundle, because OpenSSL has no trust store on Windows ────────────────
#
# curl is built against OpenSSL again (#383) - Schannel cannot do TLS 1.3 and
# NINJAL serves UniDic over TLS 1.3 only. OpenSSL brings no trust store on
# Windows, and CURLSSLOPT_NATIVE_CA does not fill the gap: with the OpenSSL
# backend curl's Windows-store importer hands it a certificate it cannot
# decode and every handshake dies with
#   error:068000DD:asn1 encoding routines::illegal padding
# The same build with a CA FILE returns 200. So the file ships. Without this
# block both installers produce an application that cannot make a single
# https request - no dictionaries, no corpus, no models, no update check -
# which is exactly what shipped.
#
# Sourced from the toolchain's own Mozilla bundle when present, else fetched.
# It is a snapshot and it ages; refreshing it is a release chore.
#
# macOS ships it too (spec 028 R6): the vendored curl 8.15 with OpenSSL
# cannot read the Apple keychain (8.17 can), so a bundle is what a Mac has.
# There the source is the system's own /etc/ssl/cert.pem.
if(WIN32 OR APPLE)
  set(KAIWA_CA_BUNDLE "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/ca-bundle.crt")
  if(NOT EXISTS "${KAIWA_CA_BUNDLE}")
    get_filename_component(_kaiwa_tc_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
    set(_ca_found "")
    foreach(_ca_candidate
        "${_kaiwa_tc_bin}/../etc/ssl/certs/ca-bundle.crt"
        "${_kaiwa_tc_bin}/../ssl/certs/ca-bundle.crt"
        "C:/msys64/ucrt64/etc/ssl/certs/ca-bundle.crt"
        "/etc/ssl/cert.pem")
      if(EXISTS "${_ca_candidate}")
        set(_ca_found "${_ca_candidate}")
        break()
      endif()
    endforeach()

    if(_ca_found)
      message(STATUS "CA bundle: ${_ca_found}")
      configure_file("${_ca_found}" "${KAIWA_CA_BUNDLE}" COPYONLY)
    else()
      message(STATUS "CA bundle: none in the toolchain, downloading from curl.se")
      file(DOWNLOAD "https://curl.se/ca/cacert.pem" "${KAIWA_CA_BUNDLE}" STATUS _ca_dl TLS_VERIFY ON
                    TIMEOUT 120 INACTIVITY_TIMEOUT 60) # a stalled network fails instead of hanging
      list(GET _ca_dl 0 _ca_dl_code)
      if(NOT _ca_dl_code EQUAL 0)
        list(GET _ca_dl 1 _ca_dl_msg)
        file(REMOVE "${KAIWA_CA_BUNDLE}")
        message(FATAL_ERROR
          "No CA bundle available (${_ca_dl_msg}). The build would produce an "
          "application unable to make any https request; refusing to do that "
          "silently. Place a bundle at ${KAIWA_CA_BUNDLE} and re-run.")
      endif()
    endif()
  endif()
endif()

# ─── Copy UCRT64 / MinGW runtime DLLs into the output directory ───────────────
# The installer copies everything from build/bin, so these must be present there.
if(WIN32 AND MINGW)
  # A cross build names the folder (cmake/toolchains/mingw-w64-ucrt.cmake).
  if(KAIWA_MINGW_BIN_DIR)
    set(MINGW_BIN_DIR "${KAIWA_MINGW_BIN_DIR}")
  else()
    get_filename_component(MINGW_BIN_DIR "${CMAKE_CXX_COMPILER}" DIRECTORY)
  endif()

  # Core MinGW runtime
  set(UCRT64_RUNTIME_DLLS
    libgcc_s_seh-1.dll
    libstdc++-6.dll
    libwinpthread-1.dll
  )

  # OpenSSL is back on Windows (#383): curl is built against it again, so
  # these two ship. They are the 6.2 MB the Schannel switch once saved —
  # which is what TLS 1.3 costs on Windows 10.
  list(APPEND UCRT64_RUNTIME_DLLS
    libssl-3-x64.dll
    libcrypto-3-x64.dll
  )

  # Compression / archive libraries (used by kaiwa_core via libarchive)
  list(APPEND UCRT64_RUNTIME_DLLS
    libarchive-13.dll
    libbz2-1.dll
    liblzma-5.dll
    libzstd.dll
    liblz4.dll
    libb2-1.dll
    zlib1.dll
    libexpat-1.dll
    libiconv-2.dll
  )

  # libcurl's own dependency chain. Absent from this list until 0.40.25,
  # which is how that release shipped a game that would not start: libcurl
  # imports libbrotlidec, and Windows reported the first missing name it
  # hit. There were four.
  #
  # Nothing caught it because a developer machine has MSYS2's bin on PATH,
  # so every one of these resolves locally and the app launches fine — the
  # smoke test passed on a build that was already broken for users. The
  # guard against a repeat is tools/check_shipped_dlls.py, which walks the
  # import graph against build/bin ALONE and refuses to consult PATH.
  #
  # Second-level dependencies are here too, and they are why a partial fix
  # would have failed again on the next name: brotlidec needs brotlicommon,
  # and idn2 needs intl and unistring (iconv is already above).
  list(APPEND UCRT64_RUNTIME_DLLS
    libbrotlidec.dll
    libbrotlicommon.dll
    libidn2-0.dll
    libintl-8.dll
    libunistring-5.dll
    libnghttp2-14.dll
    libssh2-1.dll
  )

  # OpenCV + image codec dependencies (used by PaddleOCR path)
  if(KAIWA_WITH_PADDLEOCR)
    # These names carry versions, and the versions move: OpenCV 4.12 ships
    # libopencv_core-412.dll where 5.0 ships -500, and the OpenEXR/Imath
    # chain renames on nearly every minor (3_3 -> 3_4, Imath 3_1 -> 3_2).
    # A hardcoded list is therefore a build break waiting for the next
    # upgrade - it is exactly what failed first when OpenCV 5 landed
    # (#330). Glob the version-suffixed families instead: only one of each
    # is installed in the prefix, so the pattern resolves uniquely, and a
    # package bump stops being our problem.
    # A statically linked OpenCV has no DLLs to copy, and no codec chain
    # behind it either - the whole list below is a package-build concern.
    # Guarded on the OPTION rather than KAIWA_OPENCV_IS_STATIC because this
    # runs before OpenCV is selected further down.
    if(NOT KAIWA_VENDOR_OPENCV)
    set(_versioned_dll_globs
      libopencv_core-*.dll
      libopencv_imgproc-*.dll
      libopencv_imgcodecs-*.dll
      # OpenCV 5 moved the contour/geometry entry points into their own
      # module, so it is a real runtime dependency there and simply absent
      # in 4 - the glob covers both without a version test.
      libopencv_geometry-*.dll
      libOpenEXR-*.dll
      libOpenEXRCore-*.dll
      libOpenEXRUtil-*.dll
      libImath-*.dll
      libIex-*.dll
      libIlmThread-*.dll
      libopenjph-*.dll
    )
    foreach(_glob ${_versioned_dll_globs})
      file(GLOB _matches RELATIVE "${MINGW_BIN_DIR}" "${MINGW_BIN_DIR}/${_glob}")
      foreach(_match ${_matches})
        # PyImath and friends match some patterns without being ours.
        if(NOT _match MATCHES "Py")
          list(APPEND UCRT64_RUNTIME_DLLS "${_match}")
        endif()
      endforeach()
    endforeach()

    list(APPEND UCRT64_RUNTIME_DLLS
      libjpeg-8.dll
      libpng16-16.dll
      libtiff-6.dll
      libwebp-7.dll
      libwebpdemux-2.dll
      libwebpmux-3.dll
      libsharpyuv-0.dll
      libopenjp2-7.dll
      libdeflate.dll
      libjbig-0.dll
      libLerc.dll
      libtbb12.dll
      # OpenCV 5's imgcodecs adds JPEG XL, AVIF and their dependencies.
      # Missing on an OpenCV 4 prefix, and the copy step skips what does
      # not exist, so listing them is safe on both.
      libjxl.dll
      libjxl_cms.dll
      libjxl_threads.dll
      libavif-16.dll
      libaom.dll
      libdav1d-7.dll
      libSvtAv1Enc-3.dll
      libyuv.dll
      libhwy.dll
      libbrotlicommon.dll
      libbrotlidec.dll
      libbrotlienc.dll
    )
    endif()
  endif()

  set(_copy_commands)
  foreach(_dll ${UCRT64_RUNTIME_DLLS})
    if(EXISTS "${MINGW_BIN_DIR}/${_dll}")
      list(APPEND _copy_commands
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${MINGW_BIN_DIR}/${_dll}"
          "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/${_dll}")
    else()
      message(WARNING "UCRT64 runtime DLL not found: ${MINGW_BIN_DIR}/${_dll}")
    endif()
  endforeach()

  add_custom_target(CopyRuntimeDeps ALL
    ${_copy_commands}
    COMMENT "Copying UCRT64 runtime DLLs to ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
  )

  # The installer packages the build/bin/*.dll wildcard, so with `-j 12` it
  # could be zipped while CopyRuntimeDeps was still running, missing
  # whichever DLLs had not landed yet. A race that only shows up under
  # parallelism is the worst kind to ship blind.
  if(TARGET BuildInstaller)
    add_dependencies(BuildInstaller CopyRuntimeDeps)
  endif()
endif()

add_custom_target(BasicSettings ALL DEPENDS ${BasicSettingsFile})
get_filename_component(BasicSettingsFileName ${BasicSettingsFile} NAME_WE)
add_custom_command(TARGET BasicSettings PRE_BUILD      
        COMMENT "Copying settings file ${BasicSettingsFile}"
        COMMAND ${CMAKE_COMMAND} -E copy ${BasicSettingsFile} "${CMAKE_BINARY_DIR}/${BasicSettingsFileName}.yml"
)

#Build command-line tool
if(KAIWA_LENS_WITH_CMDTOOL)  
  add_subdirectory(src/kaiwa_cli)
  target_include_directories(KAIWA_CLI PUBLIC
    src/kaiwa_core/include
    src/kaiwa_core/include/dicts
    src/kaiwa_core/cpp
    src/kaiwa_core/src)
  target_include_directories(KAIWA_CLI SYSTEM PUBLIC
    ${LUA_INCLUDE_DIR}
    externals/logger
    externals/yaml-cpp/include)
  # Where the application's files live (spec 027 T008a).
  target_link_libraries(KAIWA_CLI PUBLIC KaiwaVersion kaiwa_platform_core)
  add_dependencies(KAIWA_CLI KAIWA_CORE)
endif()

if (KAIWA_LENS_WITH_KAIWALIB)
  target_include_directories(KAIWA_CORE PUBLIC ${CMAKE_BINARY_DIR}/lua)
  # Vendored, so SYSTEM: their headers are not checked (strict_warnings.cmake).
  target_include_directories(KAIWA_CORE SYSTEM PUBLIC externals)
  target_include_directories(KAIWA_CORE SYSTEM PUBLIC externals/curl/include externals/libxml2/include)
  target_include_directories(KAIWA_CORE SYSTEM PUBLIC ${LUA_INCLUDE_DIR} externals/SQLiteCpp/include)
  target_include_directories(KAIWA_CORE SYSTEM PUBLIC externals/logger)
  target_include_directories(KAIWA_CORE SYSTEM PUBLIC externals/yaml-cpp/include)
  target_include_directories(KAIWA_CORE SYSTEM PUBLIC externals/rapidcsv/src)
  target_include_directories(KAIWA_CORE SYSTEM PUBLIC ${CMAKE_BINARY_DIR}/externals/libxml2)
endif()

if (KAIWA_LENS_WITH_APP)
  if (KAIWA_DESKTOP)
    add_subdirectory(src/kaiwa_app)
    target_include_directories(KAIWA_APP PUBLIC
      src/kaiwa_core/include
      src/kaiwa_core/include/dicts
      src/kaiwa_core/cpp
      src/kaiwa_core/src)
    target_include_directories(KAIWA_APP SYSTEM PUBLIC
      ${LUA_INCLUDE_DIR}
      externals/logger
      externals/yaml-cpp/include)
    target_link_libraries(KAIWA_APP PUBLIC KaiwaVersion KAIWA_CORE tinyLog nlohmann_json::nlohmann_json)
    add_dependencies(KAIWA_APP KAIWA_CORE)

    # The standalone ZIP updater (#370) is gone, source and all. The
    # application downloads its own installer, verifies it and hands off to
    # a silent Inno install (app_update_window.cc).
    # It survived as unbuilt source for a while; it also contained an
    # unsafe archive extraction, so leaving it lying about was a liability
    # for no benefit. git history has it if it is ever wanted.
  endif()
endif()

# ─── PaddleOCR Smoke Tests (desktop systems; ONNX Runtime + OpenCV) ───
if(KAIWA_WITH_PADDLEOCR AND KAIWA_DESKTOP)
  # Find OpenCV in root scope for the test target.
  #
  # Build against either major (#330). The four contour/geometry entry points
  # this code uses moved into a new `geometry` module in 5, so the component
  # list differs — but they kept their namespace and signatures, so the call
  # sites needed one conditional include and nothing else.
  #
  # 4 is tried FIRST on purpose. It is what we ship and what CI pins, and the
  # OpenCV 5 build is verified to compile and link but not yet to produce
  # identical detection geometry. A box with both installed should keep
  # building what it ships until that comparison has been run.
  # An explicitly-set OpenCV_DIR wins, whichever major it names — otherwise
  # asking for 4 first would quietly ignore it and use the system 4 instead,
  # which is worse than either default.
  # Vendored OpenCV is already configured above and its targets are in
  # scope; searching again would prefer the prefix copy.
  if(KAIWA_VENDOR_OPENCV AND OpenCV_LIBS)
    set(OpenCV_FOUND TRUE)
  endif()
  if(NOT OpenCV_FOUND AND OpenCV_DIR)
    find_package(OpenCV QUIET COMPONENTS core imgproc imgcodecs)
  endif()
  if(NOT OpenCV_FOUND)
    find_package(OpenCV 4 QUIET COMPONENTS core imgproc imgcodecs)
  endif()
  if(NOT OpenCV_FOUND)
    find_package(OpenCV 5 QUIET COMPONENTS core imgproc imgcodecs geometry)
  endif()
  # Whatever route got us to 5, the geometry module has to be linked.
  # NOT when vendoring: this re-search would find the PREFIX copy and
  # overwrite OpenCV_LIBS with its shared libraries, quietly undoing the
  # static build we just made (the vendored module list already includes
  # geometry for 5.x).
  if(OpenCV_FOUND AND NOT KAIWA_VENDOR_OPENCV AND OpenCV_VERSION_MAJOR GREATER_EQUAL 5)
    find_package(OpenCV REQUIRED COMPONENTS core imgproc imgcodecs geometry)
  endif()
  if(NOT OpenCV_FOUND AND WIN32)
    set(OpenCV_DIR "C:/msys64/ucrt64/lib/cmake/opencv4" CACHE PATH "OpenCV CMake config directory")
    find_package(OpenCV 4 QUIET COMPONENTS core imgproc imgcodecs)
  endif()

  if(NOT OpenCV_FOUND)
    message(WARNING
      "OpenCV not found (looked for 5 then 4). "
      "The OCR smoke tests will be skipped.")
  endif()

  if(OpenCV_FOUND)
    set(GTEST_DIR ${CMAKE_SOURCE_DIR}/tests/googletest)
    set(GTEST_SRC ${GTEST_DIR}/googletest)
    # googletest is built ONCE and linked by all three test binaries; it
    # was compiled separately by each (~73s a clean build).
    if(NOT TARGET kaiwa_gtest)
      include(${CMAKE_SOURCE_DIR}/cmake/googletest_shared.cmake)
    endif()
    set(GMOCK_SRC ${GTEST_DIR}/googlemock)

    set(OCR_SRC_DIR ${CMAKE_SOURCE_DIR}/src/kaiwa_app)

    # The OCR engine itself comes from the kaiwa_ocr library rather than
    # being compiled into each test binary. Normally the app has already
    # defined it; this covers a tests-only build (KAIWA_LENS_WITH_APP off).
    if(NOT TARGET kaiwa_ocr)
      include(${CMAKE_SOURCE_DIR}/cmake/ocr_shared.cmake)
    endif()

    set(OCR_SMOKE_SOURCES
      tests/cpp/ocr/tst_ppocr_smoke.cc
      tests/cpp/ocr/tst_ppocr_engine.cc
      tests/cpp/ocr/tst_image_utils.cc
      tests/cpp/ocr/tst_e2e_latency.cc
    )

    add_executable(ocr_smoke_tests tests/main.cc ${OCR_SMOKE_SOURCES})

    set_target_properties(ocr_smoke_tests PROPERTIES
      CXX_STANDARD 20
      CXX_STANDARD_REQUIRED ON
      OUTPUT_NAME "ocr_smoke_tests"
    )

    target_include_directories(ocr_smoke_tests PRIVATE
      ${OCR_SRC_DIR}
      src/kaiwa_core/include
    )
    target_include_directories(ocr_smoke_tests SYSTEM PRIVATE
      ${GTEST_SRC} ${GTEST_SRC}/include
      ${GMOCK_SRC} ${GMOCK_SRC}/include
      externals/logger
      externals
      ${OpenCV_INCLUDE_DIRS}
    )
    kaiwa_strict_warnings(ocr_smoke_tests)

    target_link_libraries(ocr_smoke_tests PRIVATE
      kaiwa_gtest
      kaiwa_ocr
      KAIWA_CORE tinyLog
      onnxruntime::onnxruntime
      ${OpenCV_LIBS}
    )

    target_compile_definitions(ocr_smoke_tests PRIVATE
      KAIWA_HAS_PADDLEOCR
      PPOCR_MODEL_DIR="${CMAKE_BINARY_DIR}/models/ppocr"
      OCR_TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data"
    )

    # The ONNX Runtime library beside the binary; on Linux found there
    # through $ORIGIN.
    add_custom_command(TARGET ocr_smoke_tests POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${ONNXRUNTIME_DLL_PATH}"
        "$<TARGET_FILE_DIR:ocr_smoke_tests>/${ONNXRUNTIME_RUNTIME_NAME}"
      COMMENT "Copying ${ONNXRUNTIME_RUNTIME_NAME} for OCR smoke tests")
    if(NOT WIN32)
      set_target_properties(ocr_smoke_tests PROPERTIES BUILD_RPATH "${KAIWA_RPATH_SELF}" INSTALL_RPATH "${KAIWA_RPATH_SELF}")
    endif()

    add_dependencies(ocr_smoke_tests PaddleOCRModels KAIWA_CORE)

    # ─── kaiwa_bench: the human-visible path, timed and scored (#380) ───
    #
    # Not a test: it measures. It needs the same OCR stack the app uses, plus
    # the dictionaries, so it lives beside the OCR test targets and shares
    # their model directory.
    # kaiwa_snippet.cc is the card builder the hover path runs; it is
    # renderer-free (cpp_tests compiles it the same way), so the bench can
    # time the card build - the stage the baseline never had.
    add_executable(kaiwa_bench src/kaiwa_bench/main.cc
      src/kaiwa_app/kaiwa_snippet.cc
      src/kaiwa_app/popup_text.cc)

    set_target_properties(kaiwa_bench PROPERTIES
      CXX_STANDARD 20
      CXX_STANDARD_REQUIRED ON
      OUTPUT_NAME "kaiwa_bench"
    )

    target_include_directories(kaiwa_bench PRIVATE
      ${OCR_SRC_DIR}
      src/kaiwa_core/include
      src/kaiwa_app
    )
    target_include_directories(kaiwa_bench SYSTEM PRIVATE
      src/kaiwa_app/readerwriterqueue
      externals/logger
      externals
      ${OpenCV_INCLUDE_DIRS}
    )
    kaiwa_strict_warnings(kaiwa_bench)

    target_link_libraries(kaiwa_bench PRIVATE
      kaiwa_ocr
      KAIWA_CORE tinyLog
      onnxruntime::onnxruntime
      ${OpenCV_LIBS}
    )

    target_compile_definitions(kaiwa_bench PRIVATE
      KAIWA_HAS_PADDLEOCR
      KAIWA_BENCH_MODEL_DIR="${CMAKE_BINARY_DIR}/models/ppocr"
      KAIWA_BENCH_CASES_DIR="${CMAKE_SOURCE_DIR}/tests/data/ocr"
    )

    # The ONNX Runtime library beside the binary; on Linux found there
    # through $ORIGIN.
    add_custom_command(TARGET kaiwa_bench POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${ONNXRUNTIME_DLL_PATH}"
        "$<TARGET_FILE_DIR:kaiwa_bench>/${ONNXRUNTIME_RUNTIME_NAME}"
      COMMENT "Copying ${ONNXRUNTIME_RUNTIME_NAME} for kaiwa_bench")
    if(NOT WIN32)
      set_target_properties(kaiwa_bench PROPERTIES BUILD_RPATH "${KAIWA_RPATH_SELF}" INSTALL_RPATH "${KAIWA_RPATH_SELF}")
    endif()

    add_dependencies(kaiwa_bench PaddleOCRModels KAIWA_CORE)

    # ─── OCR Factory & Type Unit Tests ───
    set(OCR_UNIT_SOURCES
      tests/cpp/ocr/tst_ocr_factory.cc
      tests/cpp/ocr/tst_ocr_types.cc
      tests/cpp/ocr/tst_det_rescale.cc
      # Spec 019's decision gate: hand-written contour geometry against
      # known answers, and against OpenCV while OpenCV is still here.
      tests/cpp/ocr/tst_geometry.cc
      tests/cpp/ocr/tst_raster.cc
      tests/cpp/ocr/tst_glyph_size.cc
    )

    add_executable(ocr_unit_tests tests/main.cc ${OCR_UNIT_SOURCES})

    set_target_properties(ocr_unit_tests PROPERTIES
      CXX_STANDARD 20
      CXX_STANDARD_REQUIRED ON
      OUTPUT_NAME "ocr_unit_tests"
    )

    target_include_directories(ocr_unit_tests PRIVATE
      ${OCR_SRC_DIR}
      src/kaiwa_core/include
    )
    target_include_directories(ocr_unit_tests SYSTEM PRIVATE
      ${GTEST_SRC} ${GTEST_SRC}/include
      ${GMOCK_SRC} ${GMOCK_SRC}/include
      externals/logger
      externals
      externals/curl/include
      ${OpenCV_INCLUDE_DIRS}
    )
    kaiwa_strict_warnings(ocr_unit_tests)

    target_link_libraries(ocr_unit_tests PRIVATE
      kaiwa_gtest
      kaiwa_ocr
      KAIWA_CORE tinyLog
      onnxruntime::onnxruntime
      ${OpenCV_LIBS}
      libcurl
    )

    target_compile_definitions(ocr_unit_tests PRIVATE
      KAIWA_HAS_PADDLEOCR
    )

    # The ONNX Runtime library beside the binary; on Linux found there
    # through $ORIGIN.
    add_custom_command(TARGET ocr_unit_tests POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${ONNXRUNTIME_DLL_PATH}"
        "$<TARGET_FILE_DIR:ocr_unit_tests>/${ONNXRUNTIME_RUNTIME_NAME}"
      COMMENT "Copying ${ONNXRUNTIME_RUNTIME_NAME} for OCR unit tests")
    if(NOT WIN32)
      set_target_properties(ocr_unit_tests PROPERTIES BUILD_RPATH "${KAIWA_RPATH_SELF}" INSTALL_RPATH "${KAIWA_RPATH_SELF}")
    endif()

    add_dependencies(ocr_unit_tests PaddleOCRModels KAIWA_CORE)

  else()
    message(STATUS "OpenCV not found — OCR smoke tests will not be built")
  endif()
endif()

# Vendored libraries: their headers are system headers in our targets, so
# our warnings (cmake/strict_warnings.cmake) do not land on upstream code.
kaiwa_vendored(liblua LibXml2 SQLiteCpp sqlite3 libcurl yaml-cpp tinyLog freetype
               glfw readerwriterqueue kaiwa_gtest)

install(TARGETS KAIWA_CORE DESTINATION ${CMAKE_RUNTIME_OUTPUT_DIRECTORY})