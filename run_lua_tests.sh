#!/bin/bash

LD_LIBRARY_PATH="$(pwd)/build/lib"
export LD_LIBRARY_PATH
export LUA_CPATH="./build/lib/?.so;;"

declare -a skip_tests=(
    "tests/lua/test_update.lua",
    "tests/lua/test_kana.lua"
)

should_skip() {
    local test_name="$1"
    for skip in "${skip_tests[@]}"; do
        if [[ "$test_name" == "$skip" ]]; then
            return 0
        fi
    done
    return 1
}

for test in tests/lua/*.lua; do
    if should_skip "$test"; then
        echo "Skipping test $test"
        continue
    fi

    ./build/bin/kaiwa_cli --script="$test"
    if [[ $? -ne 0 ]]; then
        echo "Test $test failed!"
        exit 1
    fi
done
