#/bin/bash
rm -rf build
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -WAKA_WITH_SERVER=ON
cmake --build build
