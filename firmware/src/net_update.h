// Internet check and updates from GitHub (the bridge fetches new firmware by itself)
#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

#include "version_cmp.h"

#ifndef GH_REPO
#define GH_REPO "affe304/victron-display"
#endif
#ifndef BOARD_ID
#define BOARD_ID "esp32"
#endif

namespace netupd {

// Call in setup() after WiFi.begin() and before Bluetooth starts: waits up to waitMs for the WiFi,
// asks GitHub for the latest version and installs it if the user asked for that (then restarts)
void atStart(uint32_t waitMs);
// The web page or the screen asked to check (1) or install (2), and the restart for it has
// happened; 0: nothing asked
uint8_t pending();

// For the screen
struct State {
  int8_t inet = -1;      // -1 not known, 0 no, 1 yes
  char latest[16] = "";  // "" until the newest version was read online
  bool newer = false;
  uint32_t ageS = 0;     // seconds since that answer
  char err[96] = "";
};
State state();
// Call from loop(). sta: connected to a WiFi network (not only our own)
void service(bool sta);
void checkNow();             // restarts the bridge to ask GitHub (before Bluetooth starts)
bool install();              // restarts to install; false if no newer version is known
void json(JsonObject o);     // for /api/status
// Told what atStart() does, for the screen: step 0 waits for the WiFi, 1 asks GitHub, 2 downloads
// (done of total bytes, version), 3 installed (it restarts now)
void onProgress(void (*cb)(uint8_t step, int done, int total, const char* version));

}  // namespace netupd
