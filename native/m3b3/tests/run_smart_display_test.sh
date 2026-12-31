#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
flags=(-std=c++20 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all)
"${CXX:-c++}" "${flags[@]}" smart_display_test.cpp -o "$out/smart"
"$out/smart"
"${CXX:-c++}" "${flags[@]}" -mavx2 -Wno-unused-function -DG6_FSR4_F4=1 -DG6_SMART_DISPLAY=1 menu_test.cpp -o "$out/menu"
"$out/menu"
