#!/bin/bash
# Host test of the EXTRAS page (native/m3b3/extras.h): the steering curve through the game's own dead zone, the in-vehicle
# check on a made-up game memory, the water shaders' signatures, search and write order, the recording block, the page's
# rows, presses and switches - under ASan + UBSan, as the default and as an FSR4 build:
#   bash native/m3b3/tests/run_extras_test.sh
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CXX=${CXX:-c++}
B=$(mktemp -d); trap 'rm -rf "$B"' EXIT
F="-std=c++20 -O1 -g -mavx2 -Wall -Wextra -Werror -Wno-unused-function -fsanitize=address,undefined -fno-sanitize-recover=all"
"$CXX" $F -o "$B/a" "$HERE/extras_test.cpp" &
"$CXX" $F -DG6_FSR4_F4=1 -o "$B/b" "$HERE/extras_test.cpp"
wait %1
"$B/a" "$HERE/../../one/settings.inc"
"$B/b" "$HERE/../../one/settings.inc"
