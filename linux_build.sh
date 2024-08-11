#/bin/bash
rm -rf build
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DWAKA_WITH_TESTS=OFF -DWAKA_WITH_TELEGRAM_BOT=OFF -DWAKA_WITH_CMDTOOL=OFF
cmake --build build