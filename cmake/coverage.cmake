# cmake/coverage.cmake
# Code coverage reporting (issue #297).
#
# The core, CLI and bot targets already compile with -fprofile-arcs
# -ftest-coverage in Debug builds, so .gcno/.gcda files have always been
# produced — nothing ever turned them into a report. This adds that step.
#
# Usage:
#   cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
#   cmake --build build --target coverage
#
# Requires gcovr (pip install gcovr) or lcov+genhtml. The target reports
# clearly when neither is installed instead of failing obscurely.
#
# On Windows, two constraints learned the hard way (#297):
#   * the build directory must be on the SAME DRIVE as the sources. gcovr
#     works in relative paths and rejects absolute ones outright, so a build
#     on C: with sources on E: aborts with "invalid relative_path value"
#     before reading a single counter;
#   * keep the build path short. zstd's nested object paths in the logger
#     submodule exceed MAX_PATH from a deep directory and the Debug build
#     fails to compile at all, with an error that blames a dependency file.
#
# NOTE: the test suite must not mutate the user's corpus for this to be
# repeatable — see issue #288. Destructive updater tests are opt-in via
# KAIWA_TEST_ALLOW_DICT_UPDATE and stay skipped here on purpose.

find_program(GCOVR_EXECUTABLE gcovr)
find_program(LCOV_EXECUTABLE lcov)
find_program(GENHTML_EXECUTABLE genhtml)

set(COVERAGE_OUTPUT_DIR "${CMAKE_BINARY_DIR}/coverage")

# Everything that is not our own code, or is generated.
#
# Anchored with .* on both sides on purpose. gcovr matches these against the
# paths it resolves, which are not always relative to the source root — the
# unanchored "externals/.*" form matched nothing, and picosha2, yaml-cpp,
# rapidcsv and the logger all still showed up in the report (#297).
set(COVERAGE_EXCLUDES
    ".*externals/.*"
    ".*/tests/.*"
    ".*/imgui/.*"
    ".*/glfw/.*"
    ".*/glad/.*"
    ".*/readerwriterqueue/.*"
    ".*/CLI11/.*"
    ".*/luaunit/.*"
    ".*/build/.*"
)

if(GCOVR_EXECUTABLE)
    set(_gcovr_excludes "")
    foreach(pattern IN LISTS COVERAGE_EXCLUDES)
        list(APPEND _gcovr_excludes --exclude "${pattern}")
    endforeach()

    add_custom_target(coverage
        COMMAND ${CMAKE_COMMAND} -E make_directory "${COVERAGE_OUTPUT_DIR}"
        # Run the suites first; keep going so a failing test still yields a report.
        COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure || ${CMAKE_COMMAND} -E true
        COMMAND ${GCOVR_EXECUTABLE}
            # By name, not by absolute path: an absolute gcov.exe made gcovr's
            # worker thread die with FileNotFoundError on MinGW (#297).
            --gcov-executable gcov
            --root "${CMAKE_SOURCE_DIR}"
            ${_gcovr_excludes}
            --html-details "${COVERAGE_OUTPUT_DIR}/index.html"
            --txt
            --print-summary
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
        COMMENT "Running tests and generating coverage report in ${COVERAGE_OUTPUT_DIR}"
        USES_TERMINAL
        VERBATIM)
    message(STATUS "Coverage: `cmake --build build --target coverage` (gcovr)")

elseif(LCOV_EXECUTABLE AND GENHTML_EXECUTABLE)
    add_custom_target(coverage
        COMMAND ${CMAKE_COMMAND} -E make_directory "${COVERAGE_OUTPUT_DIR}"
        COMMAND ${LCOV_EXECUTABLE} --directory . --zerocounters --quiet
        COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure || ${CMAKE_COMMAND} -E true
        COMMAND ${LCOV_EXECUTABLE} --directory . --capture
            --output-file "${COVERAGE_OUTPUT_DIR}/coverage.info" --quiet
        COMMAND ${LCOV_EXECUTABLE}
            --remove "${COVERAGE_OUTPUT_DIR}/coverage.info"
            "*/externals/*" "*/googletest/*" "*/imgui/*" "*/glfw/*" "*/CLI11/*"
            "*/llama.cpp/*" "*/luaunit/*" "/usr/*"
            --output-file "${COVERAGE_OUTPUT_DIR}/coverage.filtered.info" --quiet
        COMMAND ${GENHTML_EXECUTABLE} "${COVERAGE_OUTPUT_DIR}/coverage.filtered.info"
            --output-directory "${COVERAGE_OUTPUT_DIR}" --quiet
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
        COMMENT "Running tests and generating coverage report in ${COVERAGE_OUTPUT_DIR}"
        USES_TERMINAL
        VERBATIM)
    message(STATUS "Coverage: `cmake --build build --target coverage` (lcov)")

else()
    add_custom_target(coverage
        COMMAND ${CMAKE_COMMAND} -E echo
            "Coverage tooling not found. Install one of:"
        COMMAND ${CMAKE_COMMAND} -E echo
            "  pip install gcovr        (recommended)"
        COMMAND ${CMAKE_COMMAND} -E echo
            "  pacman -S lcov           (MSYS2)"
        COMMAND ${CMAKE_COMMAND} -E false
        COMMENT "Coverage tooling missing"
        VERBATIM)
    message(STATUS "Coverage: gcovr/lcov not found — the `coverage` target will explain how to install one")
endif()
