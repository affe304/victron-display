// Freenove FNK0104S: 4.0" ST7796 (320x480, used in landscape) with FT6336U touch.
#pragma once
#include "screen_draw.h"

namespace screen {

// the saved settings
void begin(uint8_t bright, bool flip, bool voice, uint8_t volume, uint8_t theme, uint8_t sleepMin,
           uint8_t idleTenths, uint8_t alarmSoc, uint8_t startTenths = 120);
void message(const char* line, float progress = -1);  // while starting: what it does, and how far (0..1)
// Call from loop(). Reads the touch screen and redraws twice a second on the pages with live
// values, once a second on the others (the pulsing "Engine charging" more often). Only what
// changed is sent to the panel. After ui.sleepMin minutes without a touch the backlight goes off; the
// next touch only wakes it.
void service(const scr::Dev* d, int n, Info& in, const Actions& a);
// True once after a setting was changed on the screen, so main can save it
bool settingsChanged(Ui& out);
void redraw();  // soon, e.g. after a device was added from the web page
void wake();    // light the screen again, e.g. for a new alarm
void showWifi(); // open the WiFi menu, e.g. after the restart that checked for an update
// A device was deleted from the web page: the device pages are counted again, so a page that was
// open (and a Delete pressed once there) must not go on with another device in its place
void devicesChanged();
// While an update is looked for or installed (setup() waits for it): its own screen, which moves
// all the time from a task of its own, also while GitHub is slow to answer, so it never looks
// stuck. updateStep() from anywhere: what it does now, and how far (0..1, below 0 not known).
void updateBegin(bool install);
void updateStep(const char* line, float progress);
void updateEnd();  // the task stops; the next service() draws the pages again
// How long drawing and sending pictures takes, for the serial console: one line; reset: start
// the maxima over
void stats(char* out, size_t n, bool reset);

}  // namespace screen
