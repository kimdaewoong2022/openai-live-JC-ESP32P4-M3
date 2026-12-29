#!/bin/sh
# Host only. Use the pinned Mbed TLS sources prepared by scripts/prepare.sh.
set -eu
cd "$(dirname "$0")"
: "${IDF_PATH:?Source the ESP-IDF export.sh first}"
tls=.tools/peer/mbedtls/mbedtls
test -f "$tls/library/gcm.c" || { echo "Run scripts/prepare.sh first." >&2; exit 1; }
work=$(mktemp -d "${TMPDIR:-/tmp}/p4-settings.XXXXXXXX")
trap 'rm -rf "$work"' EXIT
touch "$work/sdkconfig.h" "$work/esp_random.h" "$work/esp_partition.h"
printf '#define MBEDTLS_AES_C\n#define MBEDTLS_GCM_C\n' > "$work/test_config.h"
"${CC:-cc}" -std=gnu11 -Wall -Wextra -Werror -O1 -fsanitize=address,undefined \
    -I"$work" -Ifirmware/main -I"$IDF_PATH/components/esp_common/include" \
    -I"$tls/include" -DMBEDTLS_CONFIG_FILE='"test_config.h"' \
    tests/settings_test.c "$tls/library/gcm.c" "$tls/library/aes.c" \
    "$tls/library/block_cipher.c" "$tls/library/constant_time.c" \
    "$tls/library/platform_util.c" -o "$work/settings_test"
"$work/settings_test"
