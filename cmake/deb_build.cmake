# Builds KaiwaLens's .deb (spec 026 T106, research R15). Run by the target
# cmake/deb.cmake defines, as `cmake -P` with:
#   SOURCE_DIR BINARY_DIR APP_BINARY MODELS_DIR ICON_DIR VERSION OUTPUT
#
# dpkg-deb over a staged tree rather than CPack: vendored projects in this
# tree carry their own install rules, which CPack would pack too.
cmake_minimum_required(VERSION 3.21)

foreach(_var SOURCE_DIR BINARY_DIR APP_BINARY MODELS_DIR ICON_DIR VERSION OUTPUT)
  if(NOT ${_var})
    message(FATAL_ERROR "deb_build.cmake: ${_var} is not set")
  endif()
endforeach()

set(_work "${BINARY_DIR}/deb")
set(_root "${_work}/kaiwalens")
file(REMOVE_RECURSE "${_work}")
file(MAKE_DIRECTORY "${_root}/DEBIAN" "${_root}/usr/bin" "${_root}/usr/lib/kaiwalens" "${_root}/usr/share/kaiwalens"
     "${_root}/usr/share/applications" "${_root}/usr/share/metainfo" "${_root}/usr/share/doc/kaiwalens"
     "${_root}/usr/share/man/man1")

# ── The program and its own libraries ──────────────────────────────────
# /usr/bin/kaiwalens is the binary itself, not a link: Locations finds the
# resources in the share/kaiwalens beside the binary's bin.
file(COPY_FILE "${APP_BINARY}" "${_root}/usr/bin/kaiwalens")
file(CHMOD "${_root}/usr/bin/kaiwalens" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE
                                                    WORLD_READ WORLD_EXECUTE)
file(RPATH_SET FILE "${_root}/usr/bin/kaiwalens" NEW_RPATH "$ORIGIN/../lib/kaiwalens")

# Everything the binary loads from outside the system's library folders is
# ours (GLFW, ONNX Runtime, kaiwa_core, curl, ...) and goes beside it.
file(GET_RUNTIME_DEPENDENCIES
  EXECUTABLES "${APP_BINARY}"
  RESOLVED_DEPENDENCIES_VAR _resolved
  UNRESOLVED_DEPENDENCIES_VAR _unresolved
  POST_EXCLUDE_REGEXES "^/lib/" "^/lib64/" "^/usr/lib/" "^/usr/lib64/")
if(_unresolved)
  message(FATAL_ERROR "deb: cannot find ${_unresolved}")
endif()
set(_private)
foreach(_lib IN LISTS _resolved)
  get_filename_component(_name "${_lib}" NAME)
  set(_dest "${_root}/usr/lib/kaiwalens/${_name}")
  file(COPY_FILE "${_lib}" "${_dest}")
  file(CHMOD "${_dest}" PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
  # A build-tree runpath points into the build; beside each other, $ORIGIN
  # is all they need. Libraries without one need none.
  # READ_ELF leaves a variable alone when the entry is absent, so the last
  # library's answer must not carry over.
  unset(_runpath)
  unset(_rpath)
  file(READ_ELF "${_dest}" RUNPATH _runpath RPATH _rpath)
  if(_runpath OR _rpath)
    file(RPATH_SET FILE "${_dest}" NEW_RPATH "$ORIGIN")
  endif()
  list(APPEND _private "${_name}")
endforeach()
list(JOIN _private " " _private_list)
message(STATUS "deb: private libraries: ${_private_list}")

# ── Resources, desktop integration, documents ─────────────────────────
file(COPY "${MODELS_DIR}" DESTINATION "${_root}/usr/share/kaiwalens")
file(COPY "${SOURCE_DIR}/packaging/linux/org.kaiwalens.KaiwaLens.desktop"
     DESTINATION "${_root}/usr/share/applications")
# The AppStream metadata, with the release this package is: software centres
# show the version from it, and `appstreamcli validate --pedantic` reports
# releases-info-missing without it (sweep 2026-09-30).
file(READ "${SOURCE_DIR}/packaging/linux/org.kaiwalens.KaiwaLens.metainfo.xml" _metainfo)
string(TIMESTAMP _release_date "%Y-%m-%d" UTC)
string(REPLACE "</component>"
               "  <releases>\n    <release version=\"${VERSION}\" date=\"${_release_date}\"/>\n  </releases>\n</component>"
               _metainfo "${_metainfo}")
file(WRITE "${_root}/usr/share/metainfo/org.kaiwalens.KaiwaLens.metainfo.xml" "${_metainfo}")
file(GLOB _pngs "${ICON_DIR}/*.png")
if(NOT _pngs)
  message(FATAL_ERROR "deb: no icons in ${ICON_DIR}")
endif()
foreach(_png IN LISTS _pngs)
  get_filename_component(_size "${_png}" NAME_WE)
  set(_dir "${_root}/usr/share/icons/hicolor/${_size}x${_size}/apps")
  file(MAKE_DIRECTORY "${_dir}")
  file(COPY_FILE "${_png}" "${_dir}/org.kaiwalens.KaiwaLens.png")
endforeach()
# The machine-readable copyright file, its licence text from LICENSE.
file(STRINGS "${SOURCE_DIR}/LICENSE" _license_lines)
list(GET _license_lines 0 _copyright_line)
string(REGEX REPLACE "^Copyright \\(c\\) " "" _copyright_holder "${_copyright_line}")
set(_license_text "")
list(REMOVE_AT _license_lines 0)
foreach(_line IN LISTS _license_lines)
  if(_line STREQUAL "")
    string(APPEND _license_text " .\n")
  else()
    string(APPEND _license_text " ${_line}\n")
  endif()
endforeach()
file(WRITE "${_root}/usr/share/doc/kaiwalens/copyright"
     "Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/\n"
     "Upstream-Name: KaiwaLens\n"
     "Source: https://kaiwalens.org\n"
     "Comment: KaiwaLens bundles third-party libraries and dictionary data under\n"
     " their own terms, listed in THIRD-PARTY-NOTICES.md beside this file.\n\n"
     "Files: *\n"
     "Copyright: ${_copyright_holder}\n"
     "License: MIT\n"
     "${_license_text}")
file(COPY "${SOURCE_DIR}/THIRD-PARTY-NOTICES.md" DESTINATION "${_root}/usr/share/doc/kaiwalens")
# A native package's changelog, compressed as Debian policy asks.
string(TIMESTAMP _date "%a, %d %b %Y %H:%M:%S +0000" UTC)
file(WRITE "${_work}/changelog.Debian"
     "kaiwalens (${VERSION}) unstable; urgency=medium\n\n"
     "  * KaiwaLens ${VERSION}. What changed: /usr/share/doc/kaiwalens and\n"
     "    https://kaiwalens.org\n\n"
     " -- Pugnator <ookami@mail.ru>  ${_date}\n")
# A native package (no Debian revision): changelog.gz, not changelog.Debian.gz.
execute_process(COMMAND gzip -9n -c "${_work}/changelog.Debian"
                OUTPUT_FILE "${_root}/usr/share/doc/kaiwalens/changelog.gz" RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0)
  message(FATAL_ERROR "deb: gzip failed (${_rc})")
endif()

# The manual page, compressed as Debian policy asks (lintian: no-manual-page,
# sweep 2026-09-30).
execute_process(COMMAND gzip -9n -c "${SOURCE_DIR}/packaging/linux/kaiwalens.1"
                OUTPUT_FILE "${_root}/usr/share/man/man1/kaiwalens.1.gz" RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0)
  message(FATAL_ERROR "deb: gzip failed on the manual page (${_rc})")
endif()

# What lintian is told about the libraries we carry, and why.
file(MAKE_DIRECTORY "${_root}/usr/share/lintian/overrides")
file(COPY_FILE "${SOURCE_DIR}/packaging/linux/deb/lintian-overrides" "${_root}/usr/share/lintian/overrides/kaiwalens")

# ── Stripped, and the modes a package has ─────────────────────────────
# The debug information is already split off (separate_release_and_debug);
# the symbol tables go too. Files copied from a Windows checkout arrive as
# 0777: directories and programs are 0755, everything else 0644.
find_program(_strip NAMES strip REQUIRED)
execute_process(COMMAND "${_strip}" --strip-unneeded --remove-section=.comment "${_root}/usr/bin/kaiwalens"
                RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0)
  message(FATAL_ERROR "deb: strip failed on kaiwalens (${_rc})")
endif()
foreach(_name IN LISTS _private)
  execute_process(COMMAND "${_strip}" --strip-unneeded --remove-section=.comment
                          "${_root}/usr/lib/kaiwalens/${_name}" RESULT_VARIABLE _rc)
  if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "deb: strip failed on ${_name} (${_rc})")
  endif()
endforeach()
execute_process(COMMAND find "${_root}" -type d -exec chmod 0755 {} +)
execute_process(COMMAND find "${_root}/usr" -type f -exec chmod 0644 {} +)
file(CHMOD "${_root}/usr/bin/kaiwalens" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE
                                                    WORLD_READ WORLD_EXECUTE)

# ── Depends: what the system must provide, from dpkg-shlibdeps ────────
# It reads a debian/control, and is told where our own libraries are so it
# does not look for a package that provides them.
file(MAKE_DIRECTORY "${_work}/debian")
file(WRITE "${_work}/debian/control" "Source: kaiwalens\n\nPackage: kaiwalens\nArchitecture: amd64\n")
set(_elfs "${_root}/usr/bin/kaiwalens")
foreach(_name IN LISTS _private)
  list(APPEND _elfs "${_root}/usr/lib/kaiwalens/${_name}")
endforeach()
execute_process(
  COMMAND dpkg-shlibdeps -O --ignore-missing-info "-l${_root}/usr/lib/kaiwalens" ${_elfs}
  WORKING_DIRECTORY "${_work}"
  OUTPUT_VARIABLE _shlibdeps
  ERROR_VARIABLE _shlibdeps_err
  RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0)
  message(FATAL_ERROR "deb: dpkg-shlibdeps failed (${_rc}): ${_shlibdeps_err}")
endif()
if(NOT _shlibdeps MATCHES "shlibs:Depends=([^\n]*)")
  message(FATAL_ERROR "deb: dpkg-shlibdeps gave no Depends: ${_shlibdeps}")
endif()
# Plus what no library reveals: curl reads the system's trust store, a
# file (the smoke test found HTTPS failing on a system without it).
set(_depends "${CMAKE_MATCH_1}")
# And what the screen stream opens at run time (spec 067, screen_stream_x11.cc
# dlopens libXdamage and libXrandr), which dpkg-shlibdeps cannot see.
string(APPEND _depends ", libxdamage1, libxrandr2, libtbb12")

# ── The control file ──────────────────────────────────────────────────
execute_process(COMMAND du -sk "${_root}/usr" OUTPUT_VARIABLE _du)
string(REGEX MATCH "^[0-9]+" _installed_kb "${_du}")
configure_file("${SOURCE_DIR}/packaging/linux/deb/control.in" "${_root}/DEBIAN/control" @ONLY NEWLINE_STYLE UNIX)

# md5sums of every file the package installs, as dpkg keeps them.
file(GLOB_RECURSE _files RELATIVE "${_root}" "${_root}/usr/*")
list(SORT _files)
set(_md5 "")
foreach(_f IN LISTS _files)
  file(MD5 "${_root}/${_f}" _sum)
  string(APPEND _md5 "${_sum}  ${_f}\n")
endforeach()
file(WRITE "${_root}/DEBIAN/md5sums" "${_md5}")

file(REMOVE "${OUTPUT}")
execute_process(COMMAND dpkg-deb --root-owner-group -Zxz --build "${_root}" "${OUTPUT}" RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0 OR NOT EXISTS "${OUTPUT}")
  message(FATAL_ERROR "deb: dpkg-deb failed (${_rc})")
endif()
file(SIZE "${OUTPUT}" _bytes)
math(EXPR _mb "${_bytes} / 1048576")
message(STATUS "deb: ${OUTPUT} (${_mb} MB)")
message(STATUS "deb: Depends: ${_depends}")
