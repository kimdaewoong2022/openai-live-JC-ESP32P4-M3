#!/bin/sh
# Host tests with the portable Live core and ESP-IDF's cJSON. No board or network.
set -eu
cd "$(dirname "$0")"
: "${IDF_PATH:?Source the ESP-IDF export.sh first}"
work=$(mktemp -d "${TMPDIR:-/tmp}/p4-language.XXXXXXXX")
trap 'rm -rf "$work"' EXIT
mkdir "$work/freertos"
touch "$work/sdkconfig.h" "$work/freertos/FreeRTOS.h"
printf '#define esp_log_level_set(tag,level) ((void)0)\n' > "$work/esp_log.h"
printf '#define esp_timer_get_time() 1000000LL\n' > "$work/esp_timer.h"
printf '#define vTaskDelay(ticks) ((void)0)\n' > "$work/freertos/task.h"
sdk=vendor/openai-live-esp32/components
cjson="$IDF_PATH/components/json/cJSON"
"${CC:-cc}" -O1 -fsanitize=address,undefined -Wno-deprecated-declarations \
    -c "$cjson/cJSON.c" -o "$work/cJSON.o"
"${CC:-cc}" -std=gnu11 -Wall -Wextra -Werror -Wno-unused-parameter -O1 \
    -fsanitize=address,undefined -DJC_P4_DIAGNOSTICS \
    -I"$work" -I"$IDF_PATH/components/esp_common/include" -I"$cjson" \
    -I"$sdk/live/include" -I"$sdk/live_esp32/include" \
    -Ifirmware/main -Icomponents/guition_network/include \
    tests/language_test.c firmware/main/p4_live.c "$sdk/live/live.c" "$work/cJSON.o" \
    -lm -o "$work/language_test"
"$work/language_test" > /dev/null
"$work/language_test" before-init > /dev/null
echo "PASS Live language selection, call lifecycle and offer payloads"
