#!/bin/bash
# Build on Linux as the Linux CI job does (.github/workflows/linux.yml,
# spec 026): the tests, the CLI, the application, its interface test host,
# kaiwa_bench and the OCR suites, with OCR.
#
# The baseline the packages are built on is Ubuntu 26.04 with its own GCC
# (research R13); the CI job lists the packages it installs. Older systems
# are best effort. Extra CMake options pass through:
#
#   ./tools/linux_build.sh                               # Release, into build/
#   ./tools/linux_build.sh -DCMAKE_BUILD_TYPE=Debug
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DKAIWA_LENS_WITH_APP=ON -DKAIWA_WITH_PADDLEOCR=ON "$@"
cmake --build build --target KaiwaCPP_tests KAIWA_CLI KAIWA_APP KAIWA_UI_TESTS \
  kaiwa_bench ocr_unit_tests ocr_smoke_tests
