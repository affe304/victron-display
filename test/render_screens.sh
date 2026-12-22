#!/bin/sh
# Builds test/render_screens.cpp on Linux with LovyanGFX's framebuffer platform (only sprites are used)
set -e
cd "$(dirname "$0")/.."
L=${LGFX:-firmware/.pio/libdeps/fnk0104s/LovyanGFX/src}
mkdir -p test/out /tmp/lgfx-host
for f in $L/lgfx/v1/lgfx_v1.cpp $L/lgfx/v1/lgfx_fonts.cpp $L/lgfx/v1/LGFXBase.cpp $L/lgfx/v1/lgfx_v1_platforms.cpp \
         $L/lgfx/utility/lgfx_pngle.c $L/lgfx/utility/lgfx_tjpgd.c $L/lgfx/utility/lgfx_qoi.c $L/lgfx/utility/lgfx_miniz.c $L/lgfx/utility/lgfx_qrcode.c $(find $L/lgfx/Fonts -name "*.c"); do
  o=/tmp/lgfx-host/$(echo $f | tr / _).o
  [ -f $o ] || { case $f in *.c) gcc -O1 -DLGFX_LINUX_FB -I$L -c $f -o $o ;; *) g++ -std=c++17 -O1 -DLGFX_LINUX_FB -I$L -c $f -o $o ;; esac; }
done
g++ -std=c++17 -O1 -DLGFX_LINUX_FB -Itest/host -I$L -Ifirmware/src test/render_screens.cpp firmware/src/screen_draw.cpp \
  firmware/src/screen_model.cpp firmware/src/lang.cpp firmware/src/victron_ble.cpp firmware/src/history.cpp firmware/src/demo.cpp /tmp/lgfx-host/*.o -lpthread -o /tmp/render_screens
/tmp/render_screens
