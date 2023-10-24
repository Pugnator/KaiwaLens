#!/bin/bash

LD_LIBRARY_PATH="$(pwd)/build/lib"
export LD_LIBRARY_PATH
export LUA_CPATH="./build/lib/?.so;;"

# List of tests to skip
declare -a skip_tests=(
    "tests/lua/test_update.lua",
    "tests/lua/test_kana.lua"
)

# Function to check if a test is in the skip list
should_skip() {
    local test_name="$1"
    for skip in "${skip_tests[@]}"; do
        if [[ "$test_name" == "$skip" ]]; then
            return 0 # Return 0 if it's in the list (skip the test)
        fi
    done
    return 1 # Return 1 if it's not in the list (don't skip the test)
}

for test in tests/lua/*.lua; do
    if should_skip "$test"; then
        echo "Skipping test $test"
        continue
    fi

    ./build/bin/wakacmd --script="$test"
    if [[ $? -ne 0 ]]; then
        echo "Test $test failed!"
        exit 1
    fi
done
