#!/bin/bash

LD_LIBRARY_PATH="$(pwd)/build/bin"
export LD_LIBRARY_PATH
export LUA_CPATH="./build/bin/?.so;;"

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

    ./build/bin/wakacmd --script="$test"
    if [[ $? -ne 0 ]]; then
        echo "Test $test failed!"
        exit 1
    fi
done

rm coverage.info
lcov --gcov-tool /usr/bin/gcov-13 --capture --directory . --output-file coverage.info
lcov --remove coverage.info '/usr/*' --output-file coverage.info
lcov --remove coverage.info "$(pwd)/externals/*" --output-file coverage.info
genhtml coverage.info --output-directory coverage-report