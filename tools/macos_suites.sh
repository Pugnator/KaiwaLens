#!/usr/bin/env bash
# The macOS developer build's suites, run on the Mac itself (spec 028, US2).
#
# Owner's decision, 2026-09-29: no macOS job on GitHub; the Mac build is
# checked locally. This is what that job would have done: build with the
# macos preset and warnings as errors, print the session report, and run
# cpp_tests, the OCR suites, the dictionary-free Lua suites and the
# platform-boundary check. Run it before a version (constitution 1.2.0),
# and after any change to a file the Mac build shares.
#
#   tools/macos_suites.sh            # configure, build, test
#   tools/macos_suites.sh --no-build # test what build/ already holds
#
# Logs go to build/macos-suites/. Exit status: 0 only when every step passed.

set -uo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root" || exit 1
logs="build/macos-suites"
mkdir -p "$logs"
failed=()

step() { printf '\n=== %s\n' "$1"; }
fail() { echo "FAILED: $1"; failed+=("$1"); }

if [[ "$(uname -s)" != "Darwin" ]]; then
    echo "tools/macos_suites.sh runs on macOS only" >&2
    exit 2
fi

step "machine"
sw_vers
uname -m
clang --version | head -1

if [[ "${1:-}" != "--no-build" ]]; then
    step "configure and build (preset macos, warnings as errors)"
    if ! { cmake --preset macos -DKAIWA_WERROR=ON && cmake --build --preset macos; } >"$logs/build.log" 2>&1; then
        grep -E "error:|FAILED:" "$logs/build.log" | head -40
        fail "build (see $logs/build.log)"
        printf '\nNothing to test without a build.\n'
        exit 1
    fi
    grep -c "warning:" "$logs/build.log" | xargs echo "warnings in the log (vendored code included):"
fi

step "KaiwaLens.app (its libraries inside, its signature)"
if [[ -d build/bin/KaiwaLens.app ]] && codesign --verify --deep --strict build/bin/KaiwaLens.app; then
    codesign -dv build/bin/KaiwaLens.app 2>&1 | grep -E '^(Identifier|Signature|Authority)' | head -3
else
    fail "KaiwaLens.app missing or its signature does not verify"
fi

step "session report"
./build/bin/kaiwa_app --log-session 2>&1 | tee "$logs/session-kaiwa.log" | sed -n '/session report/,$p'

step "cpp_tests"
./build/bin/cpp_tests >"$logs/cpp_tests.log" 2>&1
grep -E '^(Passed|Skipped|Failed|Total) tests' "$logs/cpp_tests.log"
passed=$(grep -oE 'Passed tests:[[:space:]]*[0-9]+' "$logs/cpp_tests.log" | grep -oE '[0-9]+$' | tail -1)
grep "ending with [1-9]" "$logs/cpp_tests.log" && fail "cpp_tests"
# A suite that passes by skipping everything is not evidence.
[[ "${passed:-0}" -ge 100 ]] || fail "cpp_tests: only ${passed:-0} ran"

step "Mac services (clipboard, screen lock, speech, languages)"
./build/bin/platform_macos_tests >"$logs/platform_macos.log" 2>&1 || fail "platform_macos_tests"
grep -E '^(Passed|Skipped|Failed) tests' "$logs/platform_macos.log"
grep "ending with [1-9]" "$logs/platform_macos.log" && fail "platform_macos_tests"

step "OCR suites"
./build/bin/ocr_unit_tests >"$logs/ocr_unit.log" 2>&1 || fail "ocr_unit_tests"
./build/bin/ocr_smoke_tests >"$logs/ocr_smoke.log" 2>&1 || fail "ocr_smoke_tests"
grep -hE '^(Passed|Failed) tests' "$logs/ocr_unit.log" "$logs/ocr_smoke.log"

step "Lua suites (dictionary-free)"
ran=0
while read -r suite needs; do
    [[ "$needs" == "none" ]] || continue
    if ./build/bin/kaiwa_cli --script "tests/lua/$suite.lua" >"$logs/lua_$suite.log" 2>&1; then
        ran=$((ran + 1))
    else
        fail "Lua suite $suite"
    fi
done < <(grep -E '^[a-z0-9_]+[[:space:]]+(none|corpus)[[:space:]]*$' tests/lua/suites.txt)
echo "$ran ran"
[[ $ran -gt 0 ]] || fail "no Lua suite ran"

step "clang-tidy over the Mac's platform layer (spec 028 T047)"
if command -v clang-tidy >/dev/null 2>&1 || [[ -x "$(brew --prefix llvm 2>/dev/null)/bin/clang-tidy" ]]; then
    tidy=$(command -v clang-tidy || echo "$(brew --prefix llvm)/bin/clang-tidy")
    python3 tools/run_clang_tidy.py -p build --clang-tidy "$tidy" --only src/kaiwa_platform/macos \
        --allow bugprone-exception-escape >"$logs/clang-tidy.log" 2>&1 || fail "clang-tidy (see $logs/clang-tidy.log)"
    tail -3 "$logs/clang-tidy.log"
else
    fail "clang-tidy is not installed: brew install llvm"
fi

step "platform boundary"
python3 tools/check_platform_boundary.py --self-test || fail "boundary self-test"
python3 tools/check_platform_boundary.py --enforce | tail -3 || fail "platform boundary"

printf '\n'
if [[ ${#failed[@]} -eq 0 ]]; then
    echo "macOS suites: all passed"
    exit 0
fi
echo "macOS suites: ${#failed[@]} failed"
printf '  %s\n' "${failed[@]}"
exit 1
