# ─── googletest, compiled once ───────────────────────────────────────────
#
# Three test binaries - KaiwaCPP_tests, ocr_unit_tests, ocr_smoke_tests -
# each compiled gtest-all.cc and gmock-all.cc for themselves. Measured
# from ninja's log: ~88s and ~29s respectively across the three, of which
# roughly 73s is pure duplication.
#
# One static library instead. The sources are identical for all three and
# take no per-target configuration, so unlike imgui (whose test-engine
# build genuinely differs) there is nothing here that resists sharing.

set(_gtest_root "${CMAKE_SOURCE_DIR}/tests/googletest")
set(_gtest_src  "${_gtest_root}/googletest")
set(_gmock_src  "${_gtest_root}/googlemock")

add_library(kaiwa_gtest STATIC
  "${_gtest_src}/src/gtest-all.cc"
  "${_gmock_src}/src/gmock-all.cc"
)

# PUBLIC: every consumer needs the headers, and gtest-all.cc itself needs
# the non-installed source root alongside them.
target_include_directories(kaiwa_gtest PUBLIC
  "${_gtest_src}" "${_gtest_src}/include"
  "${_gmock_src}" "${_gmock_src}/include"
)

set_target_properties(kaiwa_gtest PROPERTIES
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
  POSITION_INDEPENDENT_CODE ON
)
