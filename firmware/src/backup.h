// The backup: the devices with their keys, and the settings, in one JSON file, on the SD card in the
// back of the display or as a file from the web page. main.cpp makes it from what it has stored and
// puts it back; here is what the file holds and how it is checked. Plain C++ with ArduinoJson, so
// it is tested on a PC (test/test_backup.cpp).
//
//   {"app": "victron-display", "v": 1, "fw": "1.2.0", "id": "a0b1c2d3e4f5", "saved": 1798024000,
//    "devices": [{"m": "c0:2a:41:7e:19:d3", "k": "0123…", "n": "SmartShunt", "t": 2, "i": 0}, …],
//    "settings": {"lang": 1, "ssid": "Marina", "pass": "…", …}}
//
// id: the display that made it. A display saves over a backup on its card by itself only when the
// backup is its own (or one it was restored from), so a new display with the old one's card never
// writes over what it could restore.
#pragma once
#include <ArduinoJson.h>
#include <stddef.h>
#include <stdint.h>

#include <string>

namespace backup {

constexpr const char* FILE_NAME = "/victron-display-backup.json";
constexpr const char* TMP_NAME = "/victron-display-backup.tmp";
constexpr const char* APP = "victron-display";
constexpr int VERSION = 1;
constexpr size_t MAX_SIZE = 32768;

struct Summary {
  bool ok = false;
  int devices = 0;
  uint32_t saved = 0;    // unix time it was made, 0 if the clock was not known
  char id[16] = "";      // the display that made it
  char fw[16] = "";
  const char* err = "";  // English, as the screen and the web page translate it
};

// What a backup holds, and whether it can be put back
Summary check(const char* json, size_t n);

// What is saved, without when or by whom: the same for two backups of the same devices and settings
std::string body(JsonVariantConst doc);

}  // namespace backup
