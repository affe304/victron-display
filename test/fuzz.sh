#!/bin/sh
# Builds test/fuzz.cpp with the address and undefined behaviour sanitizers and runs it.
#   sh test/fuzz.sh [seconds] [seed]
set -e
cd "$(dirname "$0")/.."
L=${LGFX:-firmware/.pio/libdeps/fnk0104s/LovyanGFX/src}
J=${AJSON:-firmware/.pio/libdeps/fnk0104s/ArduinoJson/src}
[ -d "$J" ] || J=/tmp/ArduinoJson/src
sh test/render_screens.sh >/dev/null  # the LovyanGFX objects for the PC
S="-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer"
g++ -std=c++17 -g -O1 $S -DLGFX_LINUX_FB -Itest/host -I$L -I$J -Ifirmware/src test/fuzz.cpp firmware/src/screen_draw.cpp \
  firmware/src/screen_model.cpp firmware/src/lang.cpp firmware/src/victron_ble.cpp firmware/src/history.cpp firmware/src/demo.cpp \
  firmware/src/announce.cpp firmware/src/backup.cpp firmware/src/key_match.cpp /tmp/lgfx-host/*.o -lpthread -o /tmp/fuzz
ASAN_OPTIONS=detect_leaks=0 FUZZ_TIMES=${FUZZ_TIMES:-} UBSAN_OPTIONS=print_stacktrace=1 /tmp/fuzz "${1:-60}" "${2:-12345}"
