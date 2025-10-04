#!/bin/bash

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR" || exit 1

LD_LIBRARY_PATH="$(pwd)/build/lib"
export LD_LIBRARY_PATH
export LUA_CPATH="./build/lib/?.so;;"

CLI="./build/bin/kaiwa_cli"
if [[ -x "${CLI}.exe" ]]; then
    CLI="${CLI}.exe"
fi

declare -a skip_tests=(
    "tests/lua/prepare_dict.lua"
    "tests/lua/cleanup_dict.lua"
)

usage() {
    cat <<EOF
Usage: $0 [test1.lua test2.lua ...]

Run Lua regression tests through kaiwa_cli. When no tests are provided, all tests in
tests/lua are executed except the ones listed in skip_tests.

Examples:
  $0                 # run full Lua suite
  $0 test_ichidan.lua
  $0 tests/lua/test_ichidan.lua tests/lua/test_godan.lua
EOF
}

if [[ ${1:-} == "--help" ]]; then
    usage
    exit 0
fi

should_skip() {
    local test_name="$1"
    for skip in "${skip_tests[@]}"; do
        if [[ "$test_name" == "$skip" ]]; then
            return 0
        fi
    done
    return 1
}

resolve_test_path() {
    local candidate="$1"
    if [[ -z "$candidate" ]]; then
        return 1
    fi

    if [[ -f "$candidate" ]]; then
        printf '%s\n' "$candidate"
        return 0
    fi

    local prefixed="tests/lua/$candidate"
    if [[ -f "$prefixed" ]]; then
        printf '%s\n' "$prefixed"
        return 0
    fi

    return 1
}

declare -a selected_tests=()
if [[ $# -gt 0 ]]; then
    for arg in "$@"; do
        if resolved=$(resolve_test_path "$arg"); then
            selected_tests+=("$resolved")
        else
            echo "Test '$arg' not found." >&2
            exit 1
        fi
    done
else
    while IFS= read -r -d '' file; do
        selected_tests+=("$file")
    done < <(find tests/lua -maxdepth 1 -type f -name '*.lua' -print0 | sort -z)
fi

$CLI --script=./tests/lua/prepare_dict.lua

for test in "${selected_tests[@]}"; do
    if should_skip "$test"; then
        echo "Skipping test $test"
        continue
    fi

    echo "Running $test"
    if ! $CLI --script="$test"; then
        echo "Test $test failed!" >&2
        $CLI --script=./tests/lua/cleanup_dict.lua || true
        exit 1
    fi
done

$CLI --script=./tests/lua/cleanup_dict.lua
