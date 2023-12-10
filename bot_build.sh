#/bin/bash
rm -rf build
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DWAKA_WITH_TELEGRAM_BOT=ON
cmake --build build