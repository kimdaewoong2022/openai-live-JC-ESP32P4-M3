#!/bin/sh
set -eu
cd "$(dirname "$0")"
: "${IDF_PATH:?Source the ESP-IDF export.sh first}"
export IDF_TARGET=esp32p4 IDF_COMPONENT_MANAGER=0 PYTHONDONTWRITEBYTECODE=1
export LIVE_PEER_DEPS_DIR="$PWD/../.tools/peer"
cmake -S . -B build -G Ninja -DIDF_TARGET=esp32p4 -DPYTHON="$(command -v python)" \
    -DSDKCONFIG="$PWD/build/sdkconfig"
cmake --build build --target p4_voice_link.elf --parallel 6
python -m esp_idf_size build/p4_voice_link.map

# Check that section garbage collection did not remove the actual transport and codec.
riscv32-esp-elf-nm --defined-only build/p4_voice_link.elf > build/symbols.txt
for symbol in live_session_create live_esp32_init peer_connection_create \
    usrsctp_init_nothreads srtp_protect mbedtls_ssl_handshake esp_http_client_open \
    esp_opus_enc_process esp_opus_dec_decode; do
    grep -E " T ${symbol}$" build/symbols.txt || {
        echo "Missing symbol $symbol" >&2
        exit 1
    }
done
printf '%s\n' P4_VOICE_LINK_PASS
