#!/bin/sh
set -eu
cd "$(dirname "$0")"
: "${IDF_PATH:?Source the ESP-IDF export.sh first}"
export IDF_TARGET=esp32p4 IDF_COMPONENT_MANAGER=0 PYTHONDONTWRITEBYTECODE=1
case ${1:-core} in
    core|audio) target=${1:-core} ;;
    *) echo "Usage: $0 [core|audio]" >&2; exit 1 ;;
esac
defaults=sdkconfig.defaults
if [ "$target" = audio ]; then defaults="$defaults;audio.defaults"; fi
cmake -DSDKCONFIG_DEFAULTS="$defaults" -S . -B "build-$target" -G Ninja -DIDF_TARGET=esp32p4 -DPROBE="$target" \
    -DSDKCONFIG="$PWD/build-$target/sdkconfig" -DPYTHON="$(command -v python)"
cmake --build "build-$target" --parallel 8
