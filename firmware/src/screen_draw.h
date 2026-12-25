// The screen's pages, drawn with LovyanGFX on anything that can be drawn on (the panel or a
// sprite). Does not touch any hardware, so test/render_screens.cpp draws the same pages on a PC.
#pragma once
#include <LovyanGFX.hpp>

#include "history.h"
#include "screen_model.h"

namespace screen {

constexpr int W = 480, H = 320, TAB_H = 52, CH = H - TAB_H;  // landscape

struct Near {  // a Victron device in range that has not been added
  uint64_t mac = 0;
  uint8_t rt = 0;
  int8_t rssi = 0;
  bool readout = false;  // false: instant readout is off in the device
  char name[33] = "";    // its Bluetooth name, if it sent one
};

struct WifiNet {  // a network found by a WiFi search
  char ssid[33] = "";
  int8_t rssi = 0;
  bool open = false;  // no password
};

struct Info {
  const char* fw = "";
  bool staOk = false;
  const char* staSsid = "";
  char ip[16] = "";
  bool apOn = false;
  const char* apSsid = "";
  const char* apPass = "";
  const char* host = "";
  uint8_t wifiMode = 0;      // 0 off, 1 on for a while, 2 always
  uint16_t wifiMinutes = 0;  // left while wifiMode is 1
  bool n2kOn = false, n2kHeard = false;
  uint32_t n2kSent = 0;
  bool cerboOk = false, cerboUsed = false;
  bool voiceOk = false;      // the sound chip answered
  const Near* near = nullptr;
  int nearN = 0;
  // the WiFi menu
  bool staWanted = false;     // a network for internet is chosen (staSsid)
  const WifiNet* nets = nullptr;
  int netsN = 0;
  bool scanning = false;
  // updates from GitHub
  int8_t inet = -1;           // internet: -1 not known, 0 no, 1 yes
  const char* latest = "";    // the newest version on GitHub, "" if not asked yet
  bool newer = false;
  uint32_t updAgeS = 0;       // how long ago latest was read: the answer is not looked for again until asked
  const char* updErr = "";
  // the low state of charge alarm
  bool socAlarm = false, socAlarmAcked = false;
  bool startAlarm = false, startAlarmAcked = false;  // the starter battery under its level
  // the history: the clock (0 = not known) and how many records there are
  uint32_t unixNow = 0;
  uint32_t histCount = 0;
  // the demo mode: the devices given are made up, and so is the history
  bool demo = false;
  // the time to go, calmer (scr::TtgCalm, kept up by main every second), when ttgCalmOk
  bool ttgCalmOk = false;
  double ttgCalm = 0;
  // the backup on the SD card
  uint8_t sd = 0;           // 0 no card, 1 a card without a backup, 2 a backup on it
  int sdDevices = 0;        // how many devices it holds
  uint32_t sdSaved = 0;     // unix time it was made, 0 if not known
  bool sdSame = false;      // the same as the display has now
  bool sdForeign = false;   // made by another display (the old one, when a display was changed)
  int realDevices = 0;      // devices added, also in the demo mode
};

// What the screen's buttons ask main.cpp to do
struct Actions {
  const char* (*addDevice)(uint64_t mac, const uint8_t key[16]) = nullptr;  // nullptr = ok, else an error
  // A new unit in the place of device index (a broken one changed): it keeps the name, the NMEA 2000
  // instance and what it charges. nullptr = ok, else an error
  const char* (*replaceDevice)(int index, uint64_t mac, const uint8_t key[16]) = nullptr;
  void (*deleteDevice)(int index) = nullptr;
  void (*wifi)(uint8_t mode) = nullptr;  // 0 off, 1 on for 30 min, 2 always on
  void (*n2k)(bool on) = nullptr;        // restarts
  void (*say)() = nullptr;               // read the battery status aloud
  void (*wifiScan)() = nullptr;          // search for networks (switches WiFi on for a while)
  const char* (*wifiJoin)(const char* ssid, const char* pass) = nullptr;  // nullptr = ok, else an error
  const char* (*updCheck)() = nullptr;   // ask GitHub (restarts); nullptr = ok, else an error
  const char* (*updInstall)() = nullptr; // install the newer version (restarts)
  void (*demo)(bool on) = nullptr;       // the demo mode on or off
  void (*backupLook)() = nullptr;        // the backup page opened: look at the SD card again
  void (*charges)(int device, uint8_t c) = nullptr;  // a DC-DC charger: what it charges (scr::Charges)
  const char* (*backupSave)() = nullptr;     // a backup on the card now; nullptr = ok, else an error
  const char* (*backupRestore)() = nullptr;  // put the card's backup back (restarts); nullptr = ok
  void (*factoryReset)() = nullptr;          // erase everything and start as new (restarts)
};

// The overview, the history, and everything else under Menu. The solar page (between the
// overview and the history) is there only while a solar charger is added.
enum Page : uint8_t { P_HOME, P_HIST, P_MENU, P_SOLAR };
// Menu opens on the device list. Settings › WiFi › networks › password.
enum View : uint8_t { V_LIST, V_DEVICE, V_SETTINGS, V_NEAR, V_KEY, V_WIFI, V_NETS, V_PASS, V_BACKUP, V_THEME };
// The colours. The pages look the same in all of them (the overview's energy flow too), only the
// colours change. Red night keeps the eyes used to the dark, as on the boat's instruments at night.
enum ThemeId : uint8_t { T_DAY, T_NIGHT, T_RED, T_OCEAN, T_SAND, T_SUN, T_COUNT };
const char* themeName(uint8_t t);  // in the screen's language
bool themeDark(uint8_t t);          // light figures on a dark page

struct Ui {
  Page page = P_HOME;
  View view = V_LIST;
  int sel = -1;         // device (V_DEVICE)
  int swap = -1;        // V_NEAR and V_KEY: a new unit for this device (Replace), -1: a device to add
  uint8_t group = 0;    // opened from a card on the overview: only its devices (engine, sun, battery, loads)
  int scroll = 0;       // first row shown in a list
  uint64_t mac = 0;     // device being added
  char who[40] = "";
  char key[33] = "";
  char ssid[33] = "";   // network being joined (V_PASS)
  char pass[64] = "";
  uint8_t kb = 0;       // keyboard: 0 small letters, 1 capitals (one letter), 2 and 3 digits and signs
  char msg[96] = "";
  scr::Level msgLevel = scr::L_OK;
  bool armed = false;   // Delete pressed once
  uint8_t confirm = 0;  // a question in a box over the page: 1 restore, 2 save over another display's backup, 3 factory reset
  // settings changed on the screen; screen.cpp applies them and main saves them
  uint8_t bright = 70;  // %
  bool flip = false;
  uint8_t theme = T_DAY;  // the colours (ThemeId)
  bool voice = true;
  uint8_t volume = 70;  // %
  uint8_t sleepMin = 5; // the screen goes dark after this many minutes without a touch, 0 = never
  uint8_t idleTenths = 10;  // the battery is idle while its current is within ± this, in 0.1 A
  uint8_t alarmSoc = 20;    // the low state of charge alarm, %; 0 = off
  uint8_t startTenths = 120;  // the starter battery's alarm, tenths of a volt; 0 = off
  uint8_t histQ = 0;        // the history page: hist::Qty
  uint8_t histRange = 0;    // 0: 24 h, 1: 7 days, 2: 30 days
  bool settingsChanged = false;
};

void loadFonts();
// ms: the time, for the pulsing "Engine charging"
void draw(lgfx::LovyanGFX& g, Ui& ui, const scr::Dev* d, int n, const Info& in, uint32_t ms = 0);
// While energy flows on the overview, a dot runs along each line that carries it. pulsing() says
// whether one does on the page drawn last; drawPulse() draws only the gaps between the cards again,
// for time ms, and gives where they are (x, y, w, h each) so only they need sending. Gives how many.
bool pulsing();
int drawPulse(lgfx::LovyanGFX& g, uint32_t ms, int rects[2][4]);
// The start screen: a bar filled to progress (0..1, below 0: empty) and what it is doing
void splash(lgfx::LovyanGFX& g, const char* line, uint8_t theme, float progress = -1);
// The update's own screen: a turning ring of dots, the title, a bar, the step it is on and a note.
// progress 0..1, or below 0 while not known (the bar then has a piece going back and forth).
// updateAnim() draws only the moving parts again, for time ms, and gives where they are
// (x, y, w, h each), so only they need sending.
void updateScreen(lgfx::LovyanGFX& g, uint8_t theme, const char* title, const char* line, const char* note,
                  float progress, uint32_t ms);
void updateAnim(lgfx::LovyanGFX& g, float progress, uint32_t ms, int rects[2][4]);
// A touch at x, y on what was drawn last. Changes ui and calls the actions. True: redraw.
bool press(Ui& ui, int x, int y, const scr::Dev* d, int n, const Info& in, const Actions& a);
// The button or row at x, y on the page last drawn (the last drawn lies on top): false if none
bool hit(int x, int y, int& rx, int& ry, int& rw, int& rh);
// Drawn over that button or row while the finger is on it, in a picture of w x h pixels as the
// panel takes them (16 bits, high byte first): a button goes darker (lighter at night) within
// its round shape, a row or a tab gets a light shade over all of it
void pressedLook(uint16_t* buf, int w, int h, int rx, int ry, int rw, int rh);

}  // namespace screen
