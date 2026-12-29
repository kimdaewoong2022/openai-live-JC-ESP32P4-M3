#!/bin/sh
# Host renderer only. No board, network or user data.
set -eu
cd "$(dirname "$0")"
test -s firmware/main/font.bin && test -s firmware/main/font.inc || {
    echo "Generate the P4 font assets first." >&2
    exit 1
}
mkdir -p results/screens
work=$(mktemp -d "${TMPDIR:-/tmp}/p4-ui.XXXXXXXX")
trap 'rm -f "$work/ui_test" "$work"/*.ppm; rmdir "$work"' EXIT
"${CC:-cc}" -std=gnu11 -Wall -Wextra -Werror -O1 -fsanitize=address,undefined \
    -DUI_LAYOUT_TEST -Ifirmware/main -Imain -Icomponents/guition_network/include \
    -Ivendor/openai-live-esp32/components/live_esp32/include -Ivendor/qrcodegen \
    tests/ui_test.c firmware/main/ui.c firmware/main/ui_text.c firmware/main/motion.c main/pairing_qr.c vendor/qrcodegen/qrcodegen.c \
    -o "$work/ui_test"
"$work/ui_test" "$work"
for frame in "$work"/*.ppm; do
    name=$(basename "$frame" .ppm)
    if command -v sips >/dev/null; then
        sips -s format png "$frame" --out "results/screens/$name.png" >/dev/null
    elif command -v magick >/dev/null; then
        magick "$frame" "results/screens/$name.png"
    else
        convert "$frame" "results/screens/$name.png"
    fi
done
printf '480 × 800 previews: %s/results/screens/\n' "$PWD"
if [ "$(uname)" = Darwin ] && command -v swift >/dev/null; then
    swift -module-cache-path "$PWD/.tools/swift-modules" tests/check_qr.swift
fi
