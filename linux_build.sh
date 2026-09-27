#!/bin/bash
# Build on Linux as the Linux CI job does (.github/workflows/linux.yml,
# spec 026): the tests, the CLI, both applications, the interface test host,
# kaiwa_bench and the OCR suites, with OCR and MeCab.
#
# The baseline the packages are built on is Ubuntu 22.04 with GCC 13 from
# ppa:ubuntu-toolchain-r/test; the CI job lists the packages it installs.
# Anything newer builds too. Extra CMake options pass through:
#
#   ./linux_build.sh                               # Release, into build/
#   ./linux_build.sh -DCMAKE_BUILD_TYPE=Debug
#   cmake --build build --target kotoba_appimage   # then the game's AppImage
set -euo pipefail
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DKAIWA_LENS_WITH_APP=ON -DKAIWA_WITH_PADDLEOCR=ON "$@"
cmake --build build --target KaiwaCPP_tests KAIWA_CLI KAIWA_APP KOTOBA_APP KOTOBA_UI_TESTS \
  kaiwa_bench ocr_unit_tests ocr_smoke_tests
