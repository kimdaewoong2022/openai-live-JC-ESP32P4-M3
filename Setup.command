#!/bin/sh
cd "$(dirname "$0")" || exit 1
python3 -B control.py setup
printf '\nReturn 키를 누르면 닫힙니다.'
read -r done
