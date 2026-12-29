#!/bin/sh
# Offline P4 animation regressions and GIF previews, using the firmware renderer.
set -eu
cd "$(dirname "$0")"
mkdir -p results/screens
work=$(mktemp -d "${TMPDIR:-/tmp}/p4-motion.XXXXXXXX")
trap 'rm -f "$work/motion_test"; rmdir "$work"' EXIT
"${CC:-cc}" -std=gnu11 -Wall -Wextra -Werror -O1 -fsanitize=address,undefined \
    -Ifirmware/main -Imain -Icomponents/guition_network/include \
    -Ivendor/openai-live-esp32/components/live_esp32/include -Ivendor/qrcodegen \
    tests/motion_test.c firmware/main/ui.c firmware/main/ui_text.c firmware/main/motion.c -lm -o "$work/motion_test"
"$work/motion_test" test
"${PYTHON:-python3}" -B tests/motion_gif.py "$work/motion_test"
