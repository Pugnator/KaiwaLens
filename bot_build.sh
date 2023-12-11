#/bin/bash
rm -rf build
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DPRODUCTION_BUILD=ON -DWAKA_WITH_TELEGRAM_BOT=ON -DWAKA_WITH_CMDTOOL=ON
cmake --build build