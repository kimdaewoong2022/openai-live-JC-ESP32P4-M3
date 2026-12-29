#!/bin/sh
# Build only the application image. Keep the board's partition table intact.
set -eu
cd "$(dirname "$0")"
: "${IDF_PATH:?Source the ESP-IDF export.sh first}"
export IDF_TARGET=esp32p4 IDF_COMPONENT_MANAGER=0 PYTHONDONTWRITEBYTECODE=1
export LIVE_PEER_DEPS_DIR="$PWD/../.tools/peer"
cmake -S . -B build -G Ninja -DIDF_TARGET=esp32p4 -DPYTHON="$(command -v python)" \
    -DSDKCONFIG="$PWD/build/sdkconfig" -DSDKCONFIG_DEFAULTS="sdkconfig.defaults;wifi.defaults"
cmake --build build --target app --parallel "${JOBS:-8}"
python -m esp_idf_size build/jc_p4_live.map
