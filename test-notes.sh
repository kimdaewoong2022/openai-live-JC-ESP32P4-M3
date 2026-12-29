#!/bin/sh
# Device-free USB archive, HID text, touch-triggered delivery and summary checks.
set -eu
cd "$(dirname "$0")"
work=$(mktemp -d "${TMPDIR:-/tmp}/p4-notes.XXXXXXXX")
trap 'rm -rf "$work"' EXIT
native_test() {
    name="$1"
    shift
    "${CC:-cc}" -std=gnu11 -Wall -Wextra -Werror -O1 -fsanitize=address,undefined \
        -I"$work" -Ifirmware/main -Imain -Icomponents/guition_network/include \
        -Ivendor/openai-live-esp32/components/live_esp32/include -Ivendor/qrcodegen \
        "tests/${name}_test.c" "$@" -o "$work/${name}_test"
    "$work/${name}_test"
}
native_test hid_text firmware/main/hid_text.c
native_test note_text firmware/main/note_text.c
# notes_test.c provides a mock endpoint and scheduler in place of ESP-IDF.
mkdir -p "$work/class/hid" "$work/freertos"
for header in freertos/FreeRTOS.h freertos/task.h esp_heap_caps.h tinyusb.h tinyusb_default_config.h class/hid/hid_device.h; do
    touch "$work/$header"
done
native_test notes -Wno-unused-parameter firmware/main/p4_notes.c firmware/main/ui_text.c firmware/main/note_text.c firmware/main/hid_text.c
