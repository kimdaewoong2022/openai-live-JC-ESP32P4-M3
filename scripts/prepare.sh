#!/bin/sh
# Run from an activated ESP-IDF v5.5.6 environment. No device is accessed.
set -eu
cd "$(dirname "$0")/.."
: "${IDF_PATH:?Source the ESP-IDF export.sh first}"
export IDF_TARGET=esp32p4 IDF_COMPONENT_MANAGER=1 PYTHONDONTWRITEBYTECODE=1
export IDF_COMPONENT_CACHE_PATH="$PWD/.tools/registry"
dest="$PWD/.tools/components"

check_components() {
    while read -r component expected; do
        dir="$1/espressif__${component}"
        if [ ! -f "$dir/CMakeLists.txt" ] || [ ! -f "$dir/.component_hash" ] ||
             [ "$(cat "$dir/.component_hash")" != "$expected" ]; then
            echo "Missing or mismatched component: $component" >&2
            return 1
        fi
    done <<'PINS'
esp_hosted 0dbfbec0c1cbb1bb854b16aa66457bb6b70debf677903134c769ef5874669803
esp_wifi_remote faa185898a843b9d7d0456e4094a3b5f1491a48ddd57ce0e5179e13ac6243f2c
esp_audio_codec af4663830bc73eca58febcc34a976d003465e78ed57458aa00a14b231e392ca1
esp_tinyusb 6cc731885fb4415c1dfc63e660ee5629077c3b7352e7a5eccd035586f65bca11
tinyusb 95e10bf67a64897daadb95681c032cfbbdc77240931fc23f47709a254a3db290
PINS
}

# Resolve the registry dependencies in a small independent project. The real
# firmware overrides the SDK's mbedtls component and builds offline.
mkdir -p .tools
if [ ! -d "$dest" ]; then
    stage="$(mktemp -d "$PWD/.tools/resolve.XXXXXXXX")"
    mkdir -p "$stage/main"
    cp firmware/main/idf_component.yml "$stage/main/"
    printf '%s\n' 'idf_component_register(SRCS "main.c")' > "$stage/main/CMakeLists.txt"
    printf '%s\n' 'void app_main(void) {}' > "$stage/main/main.c"
    cat > "$stage/CMakeLists.txt" <<'CMAKE'
cmake_minimum_required(VERSION 3.20)
set(COMPONENTS main)
set(PROJECT_VER "1.0.0")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(resolve_p4_components)
CMAKE
    cmake -S "$stage" -B "$stage/build" -G Ninja -DIDF_TARGET=esp32p4 -DPYTHON="$(command -v python)"
    check_components "$stage/managed_components"
    test ! -e "$dest" && mv "$stage/managed_components" "$dest"
fi
check_components "$dest"
# Keep git apply in the extracted Mbed TLS source tree instead of the parent checkout.
export GIT_CEILING_DIRECTORIES="$PWD/.tools"
python -B vendor/openai-live-esp32/tools/prepare_peer.py "$PWD/.tools/peer"
echo 'P4 components and peer dependencies ready.'
