# The application manifest of every in-house Windows executable (spec 027
# T010, research R6): UTF-8 as the process's code page, so the program's
# narrow UTF-8 paths name the files they mean under an account named in
# Cyrillic or Japanese, and long paths. tests/cpp/settings/
# tst_unicode_paths.cc is its regression test, in cpp_tests, which carries
# it too.
function(kaiwa_windows_manifest target)
  if(MSVC)
    # The linker makes a manifest of its own; CMake merges a listed one in.
    target_sources(${target} PRIVATE ${CMAKE_SOURCE_DIR}/cmake/windows/kaiwa.manifest)
  elseif(WIN32)
    set(_rc ${CMAKE_SOURCE_DIR}/cmake/windows/kaiwa_manifest.rc)
    target_sources(${target} PRIVATE ${_rc})
    set_source_files_properties(${_rc} TARGET_DIRECTORY ${target} PROPERTIES INCLUDE_DIRECTORIES
                                                                       ${CMAKE_SOURCE_DIR}/cmake/windows)
  endif()
endfunction()
