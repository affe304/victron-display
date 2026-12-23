#!/bin/sh
# The PC tests: decoding (from the bridge), key checks, and what the screen and the voice make of it
set -e
cd "$(dirname "$0")/.."
S=firmware/src
g++ -std=c++17 -Wall -I$S test/test_screen.cpp $S/screen_model.cpp $S/lang.cpp $S/announce.cpp $S/victron_ble.cpp $S/demo.cpp -o /tmp/ts && /tmp/ts
g++ -std=c++17 -O2 -I$S test/test_key_match.cpp $S/key_match.cpp $S/victron_ble.cpp -lcrypto -o /tmp/tk && /tmp/tk
g++ -std=c++17 -I$S test/test_version.cpp -o /tmp/tv && /tmp/tv
g++ -std=c++17 -Wall -I$S test/test_history.cpp $S/history.cpp -o /tmp/th && /tmp/th
g++ -std=c++17 -O2 -Wall -I$S test/test_framediff.cpp -o /tmp/td && /tmp/td
J=${ARDUINOJSON:-firmware/.pio/libdeps/fnk0104s/ArduinoJson/src}
if [ ! -d "$J" ]; then  # before the first firmware build (CI without its cache): the same version as platformio.ini
  [ -d /tmp/ArduinoJson ] || git clone -q --depth 1 --branch v7.4.3 https://github.com/bblanchon/ArduinoJson.git /tmp/ArduinoJson
  J=/tmp/ArduinoJson/src
fi
g++ -std=c++17 -Wall -I$S -I$J test/test_backup.cpp $S/backup.cpp -o /tmp/tb && /tmp/tb
