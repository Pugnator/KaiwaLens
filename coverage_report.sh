#!/bin/bash
rm coverage.info
lcov --gcov-tool /usr/bin/gcov-13 --capture --directory . --output-file coverage.info
lcov --remove coverage.info '/usr/*' --output-file coverage.info
lcov --remove coverage.info "$(pwd)/externals/*" --output-file coverage.info
genhtml coverage.info --output-directory coverage-report