#/bin/bash
rm -rf build
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DWAKA_WITH_TESTS=OFF -DWAKA_WITH_QT_GUI=ON -DWAKA_WITH_CMDTOOL=ON
cmake --build build