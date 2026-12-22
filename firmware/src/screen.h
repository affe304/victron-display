// Freenove FNK0104S: 4.0" ST7796 (320x480, used in landscape) with FT6336U touch.
#pragma once
#include "screen_draw.h"

namespace screen {

// the saved settings
void begin(uint8_t bright, bool flip, bool voice, uint8_t volume, bool night, uint8_t sleepMin,
           uint8_t idleTenths, uint8_t alarmSoc);
void message(const char* line);  // while starting
// Call from loop(). Reads the touch screen and redraws twice a second (the pulsing "Engine
// charging" more often). After ui.sleepMin minutes without a touch the backlight goes off; the
// next touch only wakes it.
void service(const scr::Dev* d, int n, Info& in, const Actions& a);
// True once after a setting was changed on the screen, so main can save it
bool settingsChanged(Ui& out);
void redraw();  // soon, e.g. after a device was added from the web page
void wake();    // light the screen again, e.g. for a new alarm
void showWifi(); // open the WiFi menu, e.g. after the restart that checked for an update

}  // namespace screen
