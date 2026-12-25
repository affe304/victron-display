// Spruce Hill Victron Bridge (was Victron Display): Victron WiFi Bridge with a screen, on a Freenove FNK0104S.
// Reads Victron BLE Instant Readout, shows it on the screen (screen.cpp), and like the bridge sends
// it on NMEA 2000 and over WiFi to a Cerbo GX.
//
// Listens to Victron BLE Instant Readout, decrypts it and sends the values over WiFi to
// the driver "victron-wifi" on a Cerbo GX, which shows every device in the device list.
//
// UDP protocol (JSON, port 18550):
//   bridge -> Cerbo  {"v":1,"t":"hello",...}  every 5 s, broadcast until the Cerbo answers
//   Cerbo -> bridge  {"v":1,"t":"ack","dev":{"<mac>":{"s":"ok","p":"SmartShunt..."}}}
//   bridge -> Cerbo  {"v":1,"t":"dev","mac":..,"role":"battery","d":{"/Soc":87.6,...}}
// A device is only sent when it has just been heard: silence means "no data".
#include <Arduino.h>
#include <ArduinoJson.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <NimBLEDevice.h>
#include <Preferences.h>
#include <SD_MMC.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_mac.h>
#include <esp_wifi.h>
#include <WiFiUdp.h>

#include <algorithm>
#include <mutex>
#include <vector>

#include "key_match.h"
#include "mbedtls/aes.h"
#if defined(N2K_ESP32_REG)
#include "n2k_esp32/NMEA2000_esp32x.h"  // the calibrator's register driver (classic ESP32)
using N2kBus = tNMEA2000_esp32;
#else
#include "NMEA2000_twai.h"
using N2kBus = tNMEA2000_twai;
#endif
#include "fw_version.h"
#include "net_update.h"
#include "n2k_map.h"
#include "victron_ble.h"
#include "web_ui.h"
#include "screen.h"
#include "voice.h"
#include "announce.h"
#include "history.h"
#include "demo.h"
#include "backup.h"
#include <esp_partition.h>
#include <time.h>

// The big figures on the screen are drawn a line at a time with a buffer on the stack (several kB
// for the 108 px font); the standard 8 kB for loop() ran out as soon as a SmartShunt was added
SET_LOOP_TASK_STACK_SIZE(24 * 1024);

#ifdef BOOT_TRACE
#define TRACE(...) do { Serial.printf("[%5lu] ", (unsigned long)millis()); Serial.printf(__VA_ARGS__); Serial.flush(); } while (0)
#else
#define TRACE(...) do {} while (0)
#endif

#define HOSTNAME "sprucehill"  // http://sprucehill.local
#define AP_SSID "Spruce Hill Victron Bridge"
#define AP_PASS "victron123"
#define UDP_PORT 18550
#define VICTRON_COMPANY_ID 0x02E1

constexpr uint32_t SEND_INTERVAL_MS = 1000;    // at most this often per device
constexpr uint32_t HELLO_INTERVAL_MS = 5000;
constexpr uint32_t CERBO_LOST_MS = 20000;
constexpr uint32_t AP_AFTER_MS = 45000;        // no WiFi this long -> open our own network
constexpr uint32_t STA_RETRY_MS = 60000;
constexpr size_t MAX_DEVICES = 16;
constexpr size_t MAX_SEEN = 32;

// ---------------------------------------------------------------- state ----

struct Device {  // configured by the user
  uint64_t mac = 0;
  uint8_t key[16] = {};
  String name;
  bool psu = false;  // Orion XS in power supply mode
  uint8_t instance = 0;  // on NMEA 2000
  uint32_t lastN2k = 0;
  uint8_t pgns = 0;  // bit i: its values give n2k::PGNS[i]
  // runtime
  uint32_t lastSent = 0;
  uint32_t lastOk = 0;
  bool wrongKey = false;
  String cerbo;    // state reported by the Cerbo
  String product;  // product name reported by the Cerbo
  std::string values = "{}";
  const char* role = "";
  // for the screen
  uint8_t rt = 0;           // record type, saved, so that a silent device stays on its page
  vble::Decoded dec;        // the latest values
  uint8_t plain[32] = {};   // the latest decrypted payload
  uint8_t plainLen = 0;
  uint8_t charges = 0;  // a DC-DC charger: the service battery from the engine, or another (scr::Charges)
};

struct Seen {  // every Victron product in range
  uint64_t mac = 0;
  uint8_t raw[40];
  uint8_t len = 0;
  int8_t rssi = 0;
  char name[33] = "";
  uint32_t last = 0;
  uint32_t lastReadout = 0;  // 0: never sent an instant readout
  uint8_t recordType = 0;
  uint16_t pid = 0;
  bool fresh = false;
  vble::Samples samples;  // to check a key against
  uint32_t sampledAt = 0;
};

static std::vector<Device> devices;
static Seen seen[MAX_SEEN];
static std::mutex seenMutex;  // the BLE callback runs in the NimBLE task

static Preferences prefs;
static WebServer server(80);
static DNSServer dns;
static WiFiUDP udp;

static String wifiSsid, wifiPass, cerboManual;
static IPAddress cerboIp;
static bool cerboKnown = false;
static uint32_t lastAck = 0, lastHello = 0;
static String driverVersion, venusVersion;
static bool apOn = false, mdnsOn = false, udpOn = false;
// WiFi is off unless it is switched on: "always" (saved, for the Cerbo and updates) or for a while
// from the screen's menu, to add devices from a phone. Off saves power.
constexpr uint32_t WIFI_TEMP_MS = 30UL * 60 * 1000;
static uint8_t wifiMode = 0;           // saved: 0 off, 2 always on
static uint32_t wifiUntil = 0;         // on until then (millis), 0 = not switched on for a while
static bool wifiRunning = false;
static bool updateBoot = false;  // started to check or install an update: the home network only, no AP yet
// WiFi must rest a few seconds between off and on: the ESP32-S3's radio driver crashed when it
// was started again right after being stopped
constexpr uint32_t WIFI_SETTLE_MS = 3000;
static uint32_t wifiChangedAt = 0;  // 0 = not switched since start-up
static bool wifiMaySwitch() { return !wifiChangedAt || millis() - wifiChangedAt > WIFI_SETTLE_MS; }
static uint32_t webAt = 0;             // the web page asked for something
static uint32_t staLostAt = 0, staRetryAt = 0, staUpAt = 0, restartAt = 0;
static String gwId;

// NMEA 2000 is off until it is switched on from the web page: it needs a CAN board
static bool n2kOn = false;
static N2kBus n2kBus((gpio_num_t)CAN_TX, (gpio_num_t)CAN_RX);
static uint32_t n2kSent = 0, n2kHeardAt = 0;
// Who the bridge hears on NMEA 2000 (diagnostics): source address, messages, last PGN
struct HeardNode { uint8_t src; uint32_t count, lastPgn, last; };
static HeardNode heardNodes[24];

// ------------------------------------------------------------ the clock ----
// For the history: from the NMEA 2000 bus (PGN 126992, sent by most GPS and plotters) or from the
// internet when WiFi has it. 0 until one of them answered.
static uint32_t clockUnix = 0, clockAtMs = 0;
static bool ntpStarted = false;
static void setClock(uint32_t unix) {
  if (unix < 1700000000u) return;  // not a real date
  clockUnix = unix;
  clockAtMs = millis();
}
static uint32_t unixNow() { return clockUnix ? clockUnix + (millis() - clockAtMs) / 1000 : 0; }
static void serviceClock() {
  if (WiFi.status() == WL_CONNECTED && !ntpStarted) {
    ntpStarted = true;
    configTime(0, 0, "pool.ntp.org", "time.google.com");
  }
  static uint32_t checked = 0;
  if (ntpStarted && millis() - checked > 10000) {
    checked = millis();
    time_t t = time(nullptr);
    if (t > 1700000000) setClock((uint32_t)t);
  }
}

static uint32_t ownAddrHeard = 0;  // messages from another node using our address
static uint32_t n2kCount[n2k::PGN_COUNT] = {}, n2kLast[n2k::PGN_COUNT] = {};  // per message
constexpr uint8_t FIRST_INSTANCE = 10;       // clear of the engine batteries, usually 0 and 1
constexpr uint32_t N2K_INTERVAL_MS = 1400;   // the standard says 1.5 s

// --------------------------------------------------------------- helpers ----

static String macText(uint64_t m, bool colons) {
  char b[18];
  uint8_t x[6];
  for (int i = 0; i < 6; i++) x[i] = m >> (40 - 8 * i);
  snprintf(b, sizeof(b), colons ? "%02X:%02X:%02X:%02X:%02X:%02X" : "%02x%02x%02x%02x%02x%02x", x[0],
           x[1], x[2], x[3], x[4], x[5]);
  return b;
}

static int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  c |= 0x20;
  return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

// Reads exactly n bytes of hex; ignores the separators people paste along.
static bool parseHex(const String& s, uint8_t* out, size_t n) {
  size_t nibbles = 0;
  for (char c : s) {
    if (c == ':' || c == '-' || isspace((unsigned char)c)) continue;
    int v = hexVal(c);
    if (v < 0 || nibbles >= 2 * n) return false;
    if (nibbles & 1) out[nibbles / 2] |= v;
    else out[nibbles / 2] = v << 4;
    nibbles++;
  }
  return nibbles == 2 * n;
}

static bool parseMac(const String& s, uint64_t& mac) {
  uint8_t b[6];
  if (!parseHex(s, b, 6)) return false;
  mac = 0;
  for (uint8_t x : b) mac = mac << 8 | x;
  return mac != 0;
}

static Device* findDevice(uint64_t mac) {
  for (auto& d : devices)
    if (d.mac == mac) return &d;
  return nullptr;
}

static uint8_t freeInstance() {
  for (uint8_t i = FIRST_INSTANCE; i < 250; i++) {
    bool taken = false;
    for (auto& d : devices) taken |= d.instance == i;
    if (!taken) return i;
  }
  return 250;
}

// The pins a CAN board may use: the ones nothing on the board uses. Taken: the screen (10-13, 45, 46),
// touch and the sound chip's I2C (15-18), the sound (1, 4, 5, 7, 8), the SD card slot (38-41, 47, 48),
// the LED (42), USB (19, 20), the serial port (43, 44), flash and PSRAM (26-37), start-up pins (0, 3);
// 22-25 do not exist. A wrong one here (a PSRAM pin) would stop the display at every start.
static bool canPinFree(int p) { return p == 2 || p == 6 || p == 9 || p == 14 || p == 21; }

// --------------------------------------------------------------- storage ----

static uint32_t backupDirtyAt = 0;  // something saved changed: a new backup on the SD card soon
static bool demoOn = false;         // the demo mode: made-up devices on the screen

static void saveDevices() {
  JsonDocument doc;
  JsonArray a = doc.to<JsonArray>();
  for (auto& d : devices) {
    JsonObject o = a.add<JsonObject>();
    char k[33];
    for (int i = 0; i < 16; i++) snprintf(k + 2 * i, 3, "%02x", d.key[i]);
    o["m"] = macText(d.mac, false);
    o["k"] = String(k);
    o["n"] = d.name;
    if (d.psu) o["p"] = 1;
    if (d.rt) o["t"] = d.rt;
    o["i"] = d.instance;
    if (d.charges) o["c"] = d.charges;
  }
  String s;
  serializeJson(doc, s);
  prefs.putBytes("devices", s.c_str(), s.length());
  backupDirtyAt = millis() | 1;
}

static void loadConfig() {
  prefs.begin("brygga", false);
  wifiSsid = prefs.getString("ssid", "");
  wifiPass = prefs.getString("pass", "");
  cerboManual = prefs.getString("cerbo", "");
  n2kOn = prefs.getBool("n2k", false);
  size_t n = prefs.getBytesLength("devices");
  if (!n) return;
  std::vector<char> buf(n);
  prefs.getBytes("devices", buf.data(), n);
  JsonDocument doc;
  if (deserializeJson(doc, buf.data(), n)) return;
  for (JsonObject o : doc.as<JsonArray>()) {
    Device d;
    if (!parseMac(o["m"] | "", d.mac) || !parseHex(o["k"] | "", d.key, 16)) continue;
    d.name = o["n"] | "";
    d.psu = (o["p"] | 0) == 1;
    d.rt = o["t"] | 0;
    d.instance = o["i"].is<int>() ? o["i"].as<int>() : freeInstance();  // saved by 1.1.0: none yet
    d.charges = (o["c"] | 0) == scr::CH_OTHER ? scr::CH_OTHER : scr::CH_SERVICE;  // 1.2.2-1.2.5's choices are not read
    devices.push_back(d);
    if (devices.size() >= MAX_DEVICES) break;
  }
}

// ---------------------------------------------------------------- backup ----
// The devices with their keys and the settings in one file (backup.h): on the SD card in the slot on
// the back, saved by itself a few seconds after anything changes, and from the web page as a file.
// A display with no devices that finds a backup on its card offers to restore it, so a display can be
// changed by moving the card. The card is read with SDMMC in 1-bit mode, on the pins Freenove gives
// for the FNK0104 boards' card slot.
static constexpr int SD_CLK = 38, SD_CMD = 40, SD_D0 = 39;
static const char* const BK_U8[] = {"lang", "bright", "volume", "sleep", "idle", "alarmsoc", "startalarm", "wifimode", "theme",
                                    "n2ktx", "n2krx", "n2ktim", "n2kaddr"};
static const char* const BK_BOOL[] = {"flip", "night", "voice", "n2k", "n2klom"};
static const char* const BK_STR[] = {"ssid", "pass", "cerbo"};
static bool sdOk = false;
static uint32_t sdTriedAt = 0;
static struct {
  uint8_t state = 0;  // 0 no card, 1 a card without a backup, 2 a backup on it
  int devices = 0;
  uint32_t saved = 0;
  bool same = false, foreign = false;
} sdInfo;

static void makeBackup(JsonDocument& doc) {
  doc["app"] = backup::APP;
  doc["v"] = backup::VERSION;
  doc["fw"] = FW_VERSION;
  doc["id"] = gwId;
  doc["saved"] = unixNow();
  JsonArray a = doc["devices"].to<JsonArray>();
  size_t n = prefs.getBytesLength("devices");
  if (n) {
    std::vector<char> buf(n);
    prefs.getBytes("devices", buf.data(), n);
    JsonDocument d;
    if (!deserializeJson(d, buf.data(), n))
      for (JsonVariant o : d.as<JsonArray>()) a.add(o);
  }
  JsonObject st = doc["settings"].to<JsonObject>();
  for (const char* k : BK_U8)
    if (prefs.isKey(k)) st[k] = prefs.getUChar(k);
  for (const char* k : BK_BOOL)
    if (prefs.isKey(k)) st[k] = prefs.getBool(k);
  for (const char* k : BK_STR)
    if (prefs.isKey(k)) st[k] = prefs.getString(k);
}

// Puts a backup back and restarts; nullptr, or what was wrong
static const char* restoreBackup(const char* json, size_t n) {
  backup::Summary sm = backup::check(json, n);
  if (!sm.ok) return sm.err;
  JsonDocument doc;
  if (deserializeJson(doc, json, n)) return "The backup file is damaged";
  String dv;
  serializeJson(doc["devices"], dv);
  prefs.putBytes("devices", dv.c_str(), dv.length());
  JsonObject st = doc["settings"];
  for (const char* k : BK_U8) {
    if (!st[k].is<int>()) continue;
    int v = st[k].as<int>();
    if ((!strcmp(k, "n2ktx") || !strcmp(k, "n2krx")) && !canPinFree(v)) continue;  // made by hand, or by mistake
    prefs.putUChar(k, (uint8_t)v);
  }
  for (const char* k : BK_BOOL)
    if (st[k].is<bool>()) prefs.putBool(k, st[k].as<bool>());
  if (!st["theme"].is<int>() && st["night"].is<bool>()) prefs.remove("theme");  // from before 1.5.0: night says it
  for (const char* k : BK_STR)
    if (st[k].is<const char*>()) prefs.putString(k, st[k].as<const char*>());
  prefs.putBool("demo", false);
  prefs.putString("bkadopt", sm.id);  // this display carries that backup on from now
  Serial.printf("Backup: restored %d devices (made by %s, version %s), restarting\n", sm.devices, sm.id, sm.fw);
  restartAt = millis() + 1500;
  return nullptr;
}

static void sdLost() {
  SD_MMC.end();
  sdOk = false;
  sdInfo = {};
}

static bool sdMount() {
  if (sdOk) return true;
  sdTriedAt = millis() | 1;
  sdOk = SD_MMC.setPins(SD_CLK, SD_CMD, SD_D0) && SD_MMC.begin("/sdcard", true, false, SDMMC_FREQ_DEFAULT, 2);
  if (!sdOk) SD_MMC.end();
  else Serial.printf("SD card: %llu MB\n", (unsigned long long)(SD_MMC.cardSize() >> 20));
  return sdOk;
}

// What the card holds now, compared with what the display has
static void sdRead() {
  sdInfo = {};
  if (!sdOk) return;
  if (SD_MMC.cardType() == CARD_NONE) return sdLost();
  sdInfo.state = 1;
  File f = SD_MMC.open(backup::FILE_NAME, "r");
  if (!f) return;
  size_t n = f.size();
  String s = n <= backup::MAX_SIZE ? f.readString() : String();
  f.close();
  backup::Summary sm = backup::check(s.c_str(), s.length());
  if (!sm.ok) return;
  sdInfo.state = 2;
  sdInfo.devices = sm.devices;
  sdInfo.saved = sm.saved;
  sdInfo.foreign = strcmp(sm.id, gwId.c_str()) != 0 && prefs.getString("bkadopt", "") != sm.id;
  JsonDocument card, now;
  deserializeJson(card, s);
  makeBackup(now);
  sdInfo.same = backup::body(card) == backup::body(now);
}

// A new backup on the card, in place of the one there; nullptr, or what was wrong
static const char* sdWrite() {
  if (!sdMount()) return "No SD card";
  JsonDocument doc;
  makeBackup(doc);
  String s;
  serializeJsonPretty(doc, s);
  File f = SD_MMC.open(backup::TMP_NAME, "w");
  if (!f) {
    sdLost();
    return "Could not save on the SD card";
  }
  size_t w = f.print(s);
  f.close();
  if (w != s.length()) {
    SD_MMC.remove(backup::TMP_NAME);
    sdLost();
    return "Could not save on the SD card";
  }
  SD_MMC.remove(backup::FILE_NAME);
  if (!SD_MMC.rename(backup::TMP_NAME, backup::FILE_NAME)) {
    sdLost();
    return "Could not save on the SD card";
  }
  sdRead();
  Serial.printf("Backup: saved on the SD card (%u bytes)\n", (unsigned)s.length());
  return nullptr;
}

// From loop(): saves a few seconds after a change, when there is something to save and the card's
// backup is this display's own (or there is none yet)
static void serviceBackup() {
  uint32_t now = millis();
  if (!backupDirtyAt || now - backupDirtyAt < 3000) return;
  backupDirtyAt = 0;
  if (devices.empty()) return;
  if (!sdOk && sdTriedAt && now - sdTriedAt < 60000) return;  // no card: looked a moment ago
  if (!sdMount()) return;
  sdRead();
  if (sdInfo.state == 2 && (sdInfo.same || sdInfo.foreign)) return;
  sdWrite();
}

// ------------------------------------------------------------- bluetooth ----

static void heard(const NimBLEAdvertisedDevice* dev) {
  // A device may send several manufacturer blocks; find Victron's
  const uint8_t* m = nullptr;
  size_t len = 0;
  std::string data;
  for (uint8_t i = 0; i < dev->getManufacturerDataCount(); i++) {
    data = dev->getManufacturerData(i);
    if (data.size() >= 6 && (uint8_t)data[0] == (VICTRON_COMPANY_ID & 0xFF) &&
        (uint8_t)data[1] == (VICTRON_COMPANY_ID >> 8)) {
      m = (const uint8_t*)data.data() + 2;
      len = data.size() - 2;
      break;
    }
  }
  vble::Header h;
  // Only 0x10 is a product advertisement. Devices in a VE.Smart network also send 0x02
  // packets, which are not instant readout.
  if (!m || !vble::parseHeader(m, len, h)) return;

  uint64_t mac = (uint64_t)dev->getAddress();
  uint32_t now = millis();
  if (!now) now = 1;

  std::lock_guard<std::mutex> lock(seenMutex);
  Seen* slot = nullptr;
  for (auto& s : seen)
    if (s.mac == mac) { slot = &s; break; }
  if (!slot) {  // a free place, otherwise the one that has been silent the longest
    for (auto& s : seen) {
      if (!s.mac) { slot = &s; break; }
      if (!slot || now - s.last > now - slot->last) slot = &s;
    }
    if (slot->mac && now - slot->last < 10000) return;  // a crowded marina
    *slot = Seen();
    slot->mac = mac;
  }
  slot->rssi = dev->getRSSI();
  slot->last = now;
  slot->pid = h.productId;
  if (h.readout) {
    vble::Samples& q = slot->samples;
    size_t n = len > sizeof(q.raw[0]) ? sizeof(q.raw[0]) : len;
    if (q.count && (q.raw[0][4] != h.recordType || q.raw[0][7] != h.keyCheck)) q.count = 0;  // new key
    bool known = q.count && now - slot->sampledAt < 800;
    for (int i = 0; i < q.count; i++) known |= !memcmp(q.raw[i] + 5, h.nonce, 2);
    if (!known) {
      if (q.count == vble::MAX_SAMPLES) {
        memmove(q.raw[0], q.raw[1], sizeof(q.raw[0]) * (vble::MAX_SAMPLES - 1));
        memmove(q.len, q.len + 1, vble::MAX_SAMPLES - 1);
        q.count--;
      }
      memcpy(q.raw[q.count], m, n);
      q.len[q.count++] = n;
      slot->sampledAt = now;
    }
    slot->len = len > sizeof(slot->raw) ? sizeof(slot->raw) : len;
    memcpy(slot->raw, m, slot->len);
    slot->recordType = h.recordType;
    slot->lastReadout = now;
    slot->fresh = true;
  }
  std::string name = dev->getName();
  if (!name.empty()) strlcpy(slot->name, name.c_str(), sizeof(slot->name));
}

class ScanCallbacks : public NimBLEScanCallbacks {
  void onDiscovered(const NimBLEAdvertisedDevice* dev) override { heard(dev); }
  void onResult(const NimBLEAdvertisedDevice* dev) override { heard(dev); }  // with the name
};
static ScanCallbacks scanCallbacks;

static bool bleUp = false;
static void startScan() {
  if (!bleUp) return;
  NimBLEScan* scan = NimBLEDevice::getScan();
  if (scan->isScanning()) scan->stop();
  scan->setScanCallbacks(&scanCallbacks, true);
  scan->setActiveScan(true);  // the device name comes in the scan response
  scan->setMaxResults(0);
  scan->setInterval(100);
  // WiFi shares the radio (our own network needs more of it); with WiFi off Bluetooth listens all the
  // time, so the values come as often as the devices send them
  scan->setWindow(!wifiRunning ? 100 : apOn ? 25 : 60);
  scan->start(0, false, true);
}

// ----------------------------------------------------------------- cerbo ----

static void sendUdp(const String& s, bool broadcast) {
  IPAddress to = broadcast ? WiFi.broadcastIP() : cerboIp;
  if (!udp.beginPacket(to, UDP_PORT)) return;
  udp.write((const uint8_t*)s.c_str(), s.length());
  udp.endPacket();
}

static void sendHello() {
  JsonDocument doc;
  doc["v"] = 1;
  doc["t"] = "hello";
  doc["gw"] = gwId;
  doc["fw"] = FW_VERSION;
  String s;
  serializeJson(doc, s);
  sendUdp(s, !cerboKnown);
}

static void receiveAcks() {
  static char buf[2048];
  while (int n = udp.parsePacket()) {
    n = udp.read((uint8_t*)buf, sizeof(buf));
    JsonDocument doc;
    if (n <= 0 || deserializeJson(doc, (const char*)buf, n)) continue;
    if ((doc["v"] | 0) != 1 || strcmp(doc["t"] | "", "ack")) continue;
    // Keep to one Cerbo: the configured one, or the first that answered
    if (cerboKnown && udp.remoteIP() != cerboIp) continue;
    if (!cerboKnown) {
      cerboIp = udp.remoteIP();
      cerboKnown = true;
    }
    lastAck = millis();
    driverVersion = doc["drv"] | "";
    venusVersion = doc["venus"] | "";
    JsonObject st = doc["dev"];
    for (auto& d : devices) {
      JsonObject o = st[macText(d.mac, false)];
      d.cerbo = o["s"] | "";
      if (o["p"].is<const char*>()) d.product = o["p"].as<const char*>();
    }
  }
}

static bool cerboOnline() { return lastAck && millis() - lastAck < CERBO_LOST_MS; }

static void aesCtr(const uint8_t* key, const uint8_t* nonce, const uint8_t* in, uint8_t* out, size_t n) {
  uint8_t ctr[16] = {nonce[0], nonce[1]}, stream[16];
  size_t off = 0;
  mbedtls_aes_context aes;
  mbedtls_aes_init(&aes);
  mbedtls_aes_setkey_enc(&aes, key, 128);
  mbedtls_aes_crypt_ctr(&aes, n, &off, ctr, stream, in, out);
  mbedtls_aes_free(&aes);
}

static void startN2k() {
  static unsigned long transmitted[n2k::PGN_COUNT + 1] = {};  // ends with 0
  for (int i = 0; i < n2k::PGN_COUNT; i++) transmitted[i] = n2k::PGNS[i].pgn;
  uint32_t unique = (uint32_t)(ESP.getEfuseMac() >> 16) & 0x1FFFFF;
  // LEN 3 (150 mA): powered from the N2K bus via a 12-5 V converter, with WiFi peaks
  n2kBus.SetProductInformation("SH-VICTRON-BRIDGE", 100, "Spruce Hill Victron Bridge", FW_VERSION,
                               "Spruce Hill Victron Bridge", 3);
  n2kBus.SetDeviceInformation(unique, 170, 35, 2046);  // battery, electrical generation
  n2kBus.SetMode(tNMEA2000::N2km_ListenAndNode, prefs.getUChar("n2kaddr", 42));
  n2kBus.EnableForward(false);
  n2kBus.ExtendTransmitMessages(transmitted);
  n2kBus.SetMsgHandler([](const tN2kMsg& m) {
    uint32_t now = millis() | 1;
    n2kHeardAt = now;
    if (m.Source == n2kBus.GetN2kSource()) ownAddrHeard++;
    HeardNode* slot = nullptr;
    for (auto& h : heardNodes)
      if (h.count && h.src == m.Source) { slot = &h; break; }
    if (!slot)
      for (auto& h : heardNodes)
        if (!h.count || (!slot && now - h.last > 60000)) { slot = &h; break; }
    if (!slot) return;
    if (slot->src != m.Source || !slot->count) *slot = HeardNode{m.Source, 0, 0, 0};
    slot->count++;
    slot->lastPgn = m.PGN;
    slot->last = now;
    if (m.PGN == 126992) {  // system date and time, for the history
      unsigned char sid;
      uint16_t days;
      double secs;
      tN2kTimeSource src;
      if (ParseN2kSystemTime(m, sid, days, secs, src) && days != 0xFFFF && !N2kIsNA(secs))
        setClock((uint32_t)days * 86400u + (uint32_t)secs);
    }
  });
  int tx = prefs.getUChar("n2ktx", CAN_TX), rx = prefs.getUChar("n2krx", CAN_RX);
  if (!canPinFree(tx) || !canPinFree(rx) || tx == rx) tx = CAN_TX, rx = CAN_RX;  // saved by an older version
  n2kBus.setPins((gpio_num_t)tx, (gpio_num_t)rx);
  n2kBus.setTiming(prefs.getUChar("n2ktim", 0));
  n2kBus.setListenOnly(prefs.getBool("n2klom", false));
  n2kBus.Open();
}

static void serviceN2k() {
  if (!n2kOn) return;
  n2kBus.ParseMessages();
  n2kBus.tick();
  if (n2kBus.ReadResetAddressChanged()) prefs.putUChar("n2kaddr", n2kBus.GetN2kSource());
}

static void sendN2k(Device& d, const vble::Decoded& dec) {
  uint32_t now = millis();
  if (d.lastN2k && now - d.lastN2k < N2K_INTERVAL_MS) return;
  d.lastN2k = now | 1;
  static uint8_t sid = 0;
  static tN2kMsg msgs[n2k::MAX_MSG];
  sid = (sid + 1) % 250;
  int n = n2k::build(dec, d.instance, sid, msgs);
  d.pgns = 0;
  for (int i = 0; i < n; i++) {
    int p = n2k::pgnIndex(msgs[i].PGN);
    if (p >= 0) d.pgns |= 1 << p;  // also when NMEA 2000 is off: the page shows what could be sent
    if (!n2kOn || !n2kBus.SendMsg(msgs[i])) continue;
    n2kSent++;
    if (p < 0) continue;
    n2kCount[p]++;
    n2kLast[p] = now | 1;
  }
}

static void serviceDevices() {
  uint32_t now = millis();
  for (auto& d : devices) {
    if (d.lastSent && now - d.lastSent < SEND_INTERVAL_MS) continue;
    Seen s;
    {
      std::lock_guard<std::mutex> lock(seenMutex);
      Seen* p = nullptr;
      for (auto& x : seen)
        if (x.mac == d.mac) p = &x;
      if (!p || !p->fresh) continue;
      p->fresh = false;
      s = *p;
    }
    vble::Header h;
    if (!vble::parseHeader(s.raw, s.len, h) || !h.readout) continue;
    d.wrongKey = h.keyCheck != d.key[0];
    if (d.wrongKey) continue;

    uint8_t plain[32];
    aesCtr(d.key, h.nonce, h.payload, plain, h.payloadLen);
    vble::Decoded dec;
    bool psu = d.psu;
    if (!vble::decode(h.recordType, plain, h.payloadLen, psu, dec)) continue;
    if (psu != d.psu) {
      d.psu = psu;
      saveDevices();
    }
    d.role = dec.role;
    d.dec = dec;
    memcpy(d.plain, plain, sizeof(plain));
    d.plainLen = h.payloadLen;
    if (d.rt != h.recordType) {
      d.rt = h.recordType;
      saveDevices();
    }
    d.values = dec.json();
    d.lastOk = d.lastSent = now ? now : 1;
    sendN2k(d, dec);

    if (!udpOn || !cerboKnown) continue;
    JsonDocument doc;
    doc["v"] = 1;
    doc["t"] = "dev";
    doc["gw"] = gwId;
    doc["mac"] = macText(d.mac, false);
    doc["pid"] = h.productId;
    doc["rt"] = h.recordType;
    doc["role"] = dec.role;
    doc["name"] = d.name;
    doc["rssi"] = s.rssi;
    doc["d"] = serialized(d.values);
    String out;
    serializeJson(doc, out);
    sendUdp(out, false);
  }
}

// -------------------------------------------------------------- web page ----

static void sendJson(int code, JsonDocument& doc) {
  String s;
  serializeJson(doc, s);
  server.sendHeader("Cache-Control", "no-store");
  server.send(code, "application/json", s);
}

static void reply(int code, const char* error = nullptr) {
  JsonDocument doc;
  if (error) doc["error"] = error;
  else doc["ok"] = true;
  sendJson(code, doc);
}

// Changes need a header that other web sites cannot send from the user's browser
static bool guarded() {
  if (server.header("X-Brygga") == "1") return true;
  reply(403, "Request not allowed");
  return false;
}

static void handleStatus() {
  uint32_t now = millis();
  webAt = now | 1;
  JsonDocument doc;
  doc["fw"] = FW_VERSION;
  doc["up"] = now / 1000;
  JsonObject w = doc["wifi"].to<JsonObject>();
  bool sta = WiFi.status() == WL_CONNECTED;
  w["ok"] = sta;
  w["ssid"] = wifiSsid;
  if (sta) {
    w["ip"] = WiFi.localIP().toString();
    w["rssi"] = WiFi.RSSI();
  }
  w["ap"] = apOn;
  netupd::json(doc["net"].to<JsonObject>());
  JsonObject sd = doc["sd"].to<JsonObject>();
  sd["card"] = sdInfo.state > 0;
  if (sdInfo.state == 2) {
    sd["devices"] = sdInfo.devices;
    sd["saved"] = sdInfo.saved;
    sd["same"] = sdInfo.same;
    sd["foreign"] = sdInfo.foreign;
  }
  if (unixNow()) sd["now"] = unixNow();
  JsonObject c = doc["cerbo"].to<JsonObject>();
  c["ok"] = cerboOnline();
  c["manual"] = cerboManual;
  if (cerboKnown) c["ip"] = cerboIp.toString();
  c["drv"] = driverVersion;
  c["venus"] = venusVersion;

  JsonObject b = doc["n2k"].to<JsonObject>();
  b["on"] = n2kOn;
  b["tx"] = n2kBus.txGpio();
  b["rx"] = n2kBus.rxGpio();
  b["sent"] = n2kSent;
  b["heard"] = n2kHeardAt && now - n2kHeardAt < 30000;
  if (n2kOn) {  // the CAN controller's own view, for finding wiring faults
    JsonObject c = b["can"].to<JsonObject>();
    c["state"] = n2kBus.state;
    c["txErr"] = n2kBus.txErrors;
    c["rxErr"] = n2kBus.rxErrors;
    c["busErr"] = n2kBus.busErrors;
    c["waiting"] = n2kBus.waiting;
    c["txFailed"] = n2kBus.txFailed;
    c["recoveries"] = n2kBus.recoveries;
    c["addr"] = n2kBus.GetN2kSource();
    c["txOk"] = n2kBus.txOk;
#if defined(N2K_ESP32_REG)
    c["kicks"] = n2kBus.kicks;
#endif
    c["arb"] = n2kBus.arbAlerts;
    c["timing"] = n2kBus.timing;
    c["lom"] = n2kBus.listenOnly();
    c["apb"] = (uint32_t)(getApbFrequency() / 1000000);
    c["ownAddr"] = ownAddrHeard;
    JsonArray tn = c["timings"].to<JsonArray>();
    for (int i = 0; i < N2kBus::TIMINGS; i++) tn.add(N2kBus::timingName(i));
    JsonArray hn = c["nodes"].to<JsonArray>();
    for (auto& h : heardNodes) {
      if (!h.count || now - h.last > 60000) continue;
      JsonObject o = hn.add<JsonObject>();
      o["src"] = h.src;
      o["n"] = h.count;
      o["pgn"] = h.lastPgn;
      o["age"] = (now - h.last) / 1000;
    }
  }
  b["next"] = freeInstance();
  JsonArray pg = b["pgn"].to<JsonArray>();
  for (int i = 0; i < n2k::PGN_COUNT; i++) {
    const n2k::PgnInfo& x = n2k::PGNS[i];
    JsonObject o = pg.add<JsonObject>();
    o["p"] = x.pgn;
    o["name"] = x.name;
    o["en"] = x.english;
    o["f"] = x.fields;
    o["from"] = x.devices;
    o["sent"] = n2kCount[i];
    if (n2kLast[i]) o["age"] = (now - n2kLast[i]) / 1000;
  }

  static Seen copy[MAX_SEEN];
  {
    std::lock_guard<std::mutex> lock(seenMutex);
    memcpy((void*)copy, (const void*)seen, sizeof(copy));
  }
  JsonArray a = doc["dev"].to<JsonArray>();
  for (auto& d : devices) {
    JsonObject o = a.add<JsonObject>();
    o["mac"] = macText(d.mac, true);
    o["name"] = d.name;
    o["product"] = d.product;
    o["role"] = d.role;
    o["inst"] = d.instance;
    o["wrongKey"] = d.wrongKey;
    o["cerbo"] = cerboOnline() ? d.cerbo : String("");
    if (d.rt) o["type"] = vble::typeName(d.rt);  // also when it is not heard (a broken one to replace)
    if (d.lastOk) {
      o["age"] = (now - d.lastOk) / 1000;
      o["d"] = serialized(d.values);
      JsonArray p = o["pgn"].to<JsonArray>();
      for (int i = 0; i < n2k::PGN_COUNT; i++)
        if (d.pgns & 1 << i) p.add(n2k::PGNS[i].pgn);
    }
    for (auto& s : copy)
      if (s.mac == d.mac) {
        o["rssi"] = s.rssi;
        o["heard"] = (now - s.last) / 1000;
        o["readout"] = s.lastReadout != 0;
        o["type"] = vble::typeName(s.recordType);
        o["supported"] = !s.lastReadout || vble::supported(s.recordType);
      }
  }
  JsonArray n = doc["near"].to<JsonArray>();
  for (auto& s : copy) {
    if (!s.mac || findDevice(s.mac) || now - s.last > 120000) continue;
    JsonObject o = n.add<JsonObject>();
    o["mac"] = macText(s.mac, true);
    o["name"] = s.name;
    o["rssi"] = s.rssi;
    o["readout"] = s.lastReadout != 0;
    if (s.lastReadout) {
      o["type"] = vble::typeName(s.recordType);
      o["supported"] = vble::supported(s.recordType);
    }
  }
  sendJson(200, doc);
}

static void handleDeviceSave() {
  if (!guarded()) return;
  uint64_t mac;
  if (!parseMac(server.arg("mac"), mac)) return reply(400, "The MAC address must have 12 characters, 0-9 and A-F.");
  Device* d = findDevice(mac);
  String keyText = server.arg("key");
  keyText.trim();
  uint8_t key[16];
  if (keyText.length() || !d) {
    if (!parseHex(keyText, key, 16)) return reply(400, "The key must have 32 characters, 0-9 and A-F.");
    std::lock_guard<std::mutex> lock(seenMutex);
    for (auto& s : seen)
      if (s.mac == mac && s.lastReadout && s.raw[7] != key[0])
        return reply(400, "The key does not belong to this device. Copy it again in VictronConnect.");
  }
  int instance = -1;
  if (server.arg("inst").length()) {
    instance = server.arg("inst").toInt();
    if (instance < 0 || instance > 250 || (!instance && server.arg("inst") != "0"))
      return reply(400, "The instance must be a number between 0 and 250.");
    for (auto& x : devices)
      if (x.instance == instance && x.mac != mac) return reply(400, "That instance is already used by another device here.");
  }
  if (!d) {
    if (devices.size() >= MAX_DEVICES) return reply(400, "The display handles at most 16 devices.");
    if (instance < 0) instance = freeInstance();
    devices.emplace_back();
    d = &devices.back();
    d->mac = mac;
    memcpy(d->key, key, 16);
  } else if (keyText.length()) {
    memcpy(d->key, key, 16);
  }
  d->wrongKey = false;
  if (instance >= 0) d->instance = instance;
  d->name = server.arg("name");
  d->name.trim();
  if (d->name.length() > 32) d->name.remove(32);
  saveDevices();
  reply(200);
}

// A key read from a screenshot: which device does it belong to, and was it read correctly?
// key = 32 hex digits, alt = "5:8,17:b" (other possible characters), mac = as read, may be wrong
static void handleMatch() {
  if (!guarded()) return;
  uint8_t read[16];
  if (!parseHex(server.arg("key"), read, 16)) return reply(400, "Could not read the key.");
  uint64_t readMac = 0;
  parseMac(server.arg("mac"), readMac);
  vble::Alt alts[10];
  int n = 0;
  String a = server.arg("alt");
  for (int i = 0; i < (int)a.length() && n < 10;) {
    int end = a.indexOf(',', i), colon = a.indexOf(':', i);
    if (end < 0) end = a.length();
    if (colon > i && colon + 1 < end) {
      int pos = a.substring(i, colon).toInt(), v = hexVal(a[colon + 1]);
      if (pos >= 0 && pos < 32 && v >= 0) alts[n++] = {(uint8_t)pos, (uint8_t)v};
    }
    i = end + 1;
  }
  static Seen copy[MAX_SEEN];
  {
    std::lock_guard<std::mutex> lock(seenMutex);
    memcpy((void*)copy, (const void*)seen, sizeof(copy));
  }
  JsonDocument doc;
  const Seen* hit = nullptr;
  const char* state = "silent";  // the device is not heard at all
  uint8_t best[16];
  memcpy(best, read, 16);
  for (auto& s : copy) {
    if (!s.mac || !s.samples.count) {
      if (s.mac && s.mac == readMac) state = "off";  // heard, but instant readout is switched off
      continue;
    }
    uint8_t k[16];
    memcpy(k, read, 16);
    vble::Match m = vble::repairKey(k, alts, n, s.samples, aesCtr);
    if (m == vble::MATCH_OK) {
      hit = &s;
      state = "ok";
      memcpy(best, k, 16);
      break;
    }
    if (s.mac == readMac || m == vble::MATCH_UNSURE) {
      hit = &s;
      // wait: more adverts are needed. wrong: this device does not use this key.
      state = m == vble::MATCH_UNSURE || !vble::supported(s.recordType) || s.samples.count < 2 ? "wait" : "wrong";
    }
  }
  doc["state"] = state;
  char text[33];
  for (int i = 0; i < 16; i++) snprintf(text + 2 * i, 3, "%02x", best[i]);
  doc["key"] = text;
  uint64_t mac = hit ? hit->mac : readMac;
  if (mac) {
    doc["mac"] = macText(mac, true);
    if (Device* d = findDevice(mac)) {
      doc["known"] = true;
      doc["name"] = d->name;
    } else if (hit) {
      doc["name"] = hit->name;
    }
  }
  if (hit) doc["type"] = vble::typeName(hit->recordType);
  if (hit) doc["supported"] = vble::supported(hit->recordType);
  sendJson(200, doc);
}

static const char* replaceDevice(size_t i, uint64_t mac, const uint8_t key[16]);  // below, beside actAdd

// A new unit in an added device's place (see replaceDevice): mac = the old one, new = the new one's MAC
static void handleDeviceReplace() {
  if (!guarded()) return;
  uint64_t mac, neu;
  uint8_t key[16];
  if (!parseMac(server.arg("mac"), mac) || !parseMac(server.arg("new"), neu))
    return reply(400, "The MAC address must have 12 characters, 0-9 and A-F.");
  if (!parseHex(server.arg("key"), key, 16)) return reply(400, "The key must have 32 characters, 0-9 and A-F.");
  for (size_t i = 0; i < devices.size(); i++)
    if (devices[i].mac == mac) {
      const char* err = replaceDevice(i, neu, key);
      if (err) return reply(400, err);
      screen::redraw();
      return reply(200);
    }
  reply(400, "The device is not there any more.");
}

static void handleDeviceDelete() {
  if (!guarded()) return;
  uint64_t mac;
  if (parseMac(server.arg("mac"), mac))
    for (size_t i = 0; i < devices.size(); i++)
      if (devices[i].mac == mac) {
        devices.erase(devices.begin() + i);
        saveDevices();
        screen::devicesChanged();
        break;
      }
  reply(200);
}

static void handleWifiScan() {
  int n = WiFi.scanComplete();
  JsonDocument doc;
  if (n == WIFI_SCAN_FAILED) WiFi.scanNetworks(true);
  doc["busy"] = n < 0;
  JsonArray a = doc["nets"].to<JsonArray>();
  for (int i = 0; i < n; i++) {
    String ssid = WiFi.SSID(i);
    bool dup = ssid.isEmpty();
    for (JsonObject o : a) dup |= ssid == (o["ssid"] | "");
    if (dup) continue;
    JsonObject o = a.add<JsonObject>();
    o["ssid"] = ssid;
    o["rssi"] = WiFi.RSSI(i);
  }
  if (n >= 0) WiFi.scanDelete();
  sendJson(200, doc);
}

static void handleWifiSave() {
  if (!guarded()) return;
  String ssid = server.arg("ssid"), pass = server.arg("pass");
  if (ssid.isEmpty() || ssid.length() > 32) return reply(400, "Choose a network.");
  if (pass.length() && (pass.length() < 8 || pass.length() > 63))
    return reply(400, "The WiFi password must have 8-63 characters.");
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  reply(200);
  restartAt = millis() + 1000;
}

static void handleCerboSave() {
  if (!guarded()) return;
  String ip = server.arg("ip");
  ip.trim();
  IPAddress parsed;
  if (ip.length() && !parsed.fromString(ip)) return reply(400, "Type an IP address, for example 192.168.1.50.");
  cerboManual = ip;
  prefs.putString("cerbo", ip);
  backupDirtyAt = millis() | 1;
  cerboKnown = ip.length() > 0;
  if (cerboKnown) cerboIp = parsed;
  lastAck = 0;
  lastHello = 0;
  reply(200);
}

static void handleN2kSave() {
  if (!guarded()) return;
  bool on = server.arg("on") == "1";
  prefs.putBool("n2k", on);
  if (server.hasArg("timing")) {  // diagnostics: applied at once, no restart
    int t = server.arg("timing").toInt();
    if (t >= 0 && t < N2kBus::TIMINGS) {
      prefs.putUChar("n2ktim", t);
      n2kBus.setTiming(t);
    }
  }
  if (server.hasArg("tx") && server.hasArg("rx")) {  // other pins: applied after a restart
    int tx = server.arg("tx").toInt(), rx = server.arg("rx").toInt();
    if (!canPinFree(tx) || !canPinFree(rx) || tx == rx)
      return reply(400, "Choose two different free pins: GPIO 2, 6, 9, 14 or 21.");
    if (tx != n2kBus.txGpio() || rx != n2kBus.rxGpio()) {
      prefs.putUChar("n2ktx", tx);
      prefs.putUChar("n2krx", rx);
      restartAt = millis() + 1000;
    }
  }
  if (server.hasArg("lom")) {
    bool l = server.arg("lom") == "1";
    prefs.putBool("n2klom", l);
    n2kBus.setListenOnly(l);
  }
  backupDirtyAt = millis() | 1;
  reply(200);
  if (on != n2kOn) restartAt = millis() + 1000;
}

static bool updateAllowed = false;
static void handleUpdateChunk() {
  HTTPUpload& up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    updateAllowed = server.header("X-Brygga") == "1";
    if (updateAllowed) {
      if (bleUp) NimBLEDevice::getScan()->stop();
      Update.begin(UPDATE_SIZE_UNKNOWN);
    }
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (updateAllowed && !Update.hasError()) Update.write(up.buf, up.currentSize);
  } else if (up.status == UPLOAD_FILE_END) {
    if (updateAllowed) Update.end(true);
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    if (updateAllowed) Update.abort();
    startScan();
  }
}
static void handleUpdateDone() {
  if (!guarded()) return;
  if (Update.hasError() || !Update.isFinished()) {
    startScan();
    return reply(400, "The file could not be installed. Choose the right update file for your board.");
  }
  reply(200);
  restartAt = millis() + 1000;
}

static void handleUpdateCheck() {
  if (!guarded()) return;
  if (WiFi.status() != WL_CONNECTED) return reply(400, "The display is not connected to a network with internet.");
  netupd::checkNow();
  reply(200);
}
static void handleUpdateOnline() {
  if (!guarded()) return;
  if (WiFi.status() != WL_CONNECTED) return reply(400, "The display is not connected to a network with internet.");
  if (!netupd::install()) return reply(400, "No newer version is known. Check for updates first.");
  reply(200);
}

// The backup as a file for the phone (it holds the keys and the WiFi password: only from the page)
static void handleBackupGet() {
  if (!guarded()) return;
  JsonDocument doc;
  makeBackup(doc);
  String s;
  serializeJsonPretty(doc, s);
  server.sendHeader("Content-Disposition", "attachment; filename=\"spruce-hill-backup.json\"");
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", s);
}
// Factory reset: done just before the restart (in loop()), so nothing saves anything after it
static bool eraseAtRestart = false;
static void factoryReset() {
  eraseAtRestart = true;
  restartAt = millis() + 1500;
}
static void handleFactoryReset() {
  if (!guarded()) return;
  factoryReset();
  reply(200);
}

static void handleRestore() {
  if (!guarded()) return;
  if (demoOn) return reply(400, "End the demo first.");
  const String& body = server.arg("plain");
  const char* err = restoreBackup(body.c_str(), body.length());
  if (err) return reply(400, err);
  reply(200);
}

static void setupWeb() {
  static const char* headers[] = {"X-Brygga"};
  server.collectHeaders(headers, 1);
  server.on("/", HTTP_GET, [] {
    server.sendHeader("Cache-Control", "no-cache");
    server.sendHeader("Content-Encoding", "gzip");
    server.send_P(200, "text/html; charset=utf-8", (const char*)INDEX_GZ, sizeof(INDEX_GZ));
  });
  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/api/device", HTTP_POST, handleDeviceSave);
  server.on("/api/match", HTTP_POST, handleMatch);
  server.on("/api/device/delete", HTTP_POST, handleDeviceDelete);
  server.on("/api/device/replace", HTTP_POST, handleDeviceReplace);
  server.on("/api/wifi/scan", HTTP_GET, handleWifiScan);
  server.on("/api/wifi", HTTP_POST, handleWifiSave);
  server.on("/api/cerbo", HTTP_POST, handleCerboSave);
  server.on("/api/n2k", HTTP_POST, handleN2kSave);
  server.on("/api/update", HTTP_POST, handleUpdateDone, handleUpdateChunk);
  server.on("/api/update/check", HTTP_POST, handleUpdateCheck);
  server.on("/api/update/online", HTTP_POST, handleUpdateOnline);
  server.on("/api/backup", HTTP_POST, handleBackupGet);
  server.on("/api/restore", HTTP_POST, handleRestore);
  server.on("/api/reset", HTTP_POST, handleFactoryReset);
  server.onNotFound([] {  // also makes phones open the page when they join our network
    server.sendHeader("Location", apOn ? "http://192.168.4.1/" : "/");
    server.send(302, "text/plain", "");
  });
  server.begin();
}

// ------------------------------------------------------------------ wifi ----

// Many ESP32-C3 Super Mini boards cannot connect at full WiFi power (antenna matching and
// supply). They start at 8.5 dBm; every other attempt uses full power, for boards that can.
static void setWifiPower(bool full) {
#ifdef WEAK_WIFI_SUPPLY
  WiFi.setTxPower(full ? WIFI_POWER_19_5dBm : WIFI_POWER_8_5dBm);
#else
  (void)full;
#endif
}

static void startAp() {
  if (apOn) return;
  apOn = true;
  // No constant reconnecting: it would keep hopping away from our own network's channel
  WiFi.setAutoReconnect(false);
  TRACE("disconnect\n");
  WiFi.disconnect();
  TRACE("ap_sta\n");
  WiFi.mode(WIFI_AP_STA);
  TRACE("softAP\n");
  WiFi.softAP(AP_SSID, AP_PASS);
  TRACE("softAP ok\n");
  setWifiPower(false);
  dns.start(53, "*", WiFi.softAPIP());
  startScan();
}

static void stopAp() {
  if (!apOn) return;
  apOn = false;
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  startScan();
}

static void serviceWifi() {
  uint32_t now = millis();
  if (WiFi.status() == WL_CONNECTED) {
    staLostAt = 0;
    if (!staUpAt) {
      staUpAt = now ? now : 1;
      if (!apOn) WiFi.setAutoReconnect(true);
      udpOn = udp.begin(UDP_PORT);
      if (!mdnsOn) mdnsOn = MDNS.begin(HOSTNAME) && MDNS.addService("http", "tcp", 80);
      lastHello = 0;
    }
    // our own network stays while it is the way in: switched on for a while, or a phone is on it
    if (apOn && now - staUpAt > 30000 && wifiMode == 2 && !WiFi.softAPgetStationNum()) stopAp();
    return;
  }
  staUpAt = 0;
  if (udpOn) {
    udp.stop();
    udpOn = false;
  }
  if (!staLostAt) staLostAt = now ? now : 1;
  if (wifiSsid.isEmpty()) return startAp();
  if (now - staLostAt > AP_AFTER_MS) startAp();
  // Searching for the WiFi disturbs our own network, so not while somebody uses it
  if (now - staRetryAt > STA_RETRY_MS && !(apOn && WiFi.softAPgetStationNum())) {
    staRetryAt = now;
    static bool full = false;
    full = !full && !apOn;
    setWifiPower(full);
    WiFi.begin(wifiSsid.c_str(), wifiPass.c_str());
  }
}

// ------------------------------------------------------------------ main ----

static void wifiStart() {
  if (wifiRunning || !wifiMaySwitch()) return;
  TRACE("wifiStart\n");
  wifiRunning = true;
  // A station that has just started dozes while it is not connected, and waking it (the next
  // WiFi call) crashed the ESP32-S3 here with a cache error. So the radio starts as an access
  // point, which never dozes, power save is switched off, and only then the station starts.
  WiFi.setSleep(WIFI_PS_NONE);
  WiFi.mode(WIFI_AP);
  esp_wifi_set_ps(WIFI_PS_NONE);
  bool ap = (wifiMode != 2 || wifiSsid.isEmpty()) && !updateBoot;
  WiFi.mode(ap ? WIFI_AP_STA : WIFI_STA);
  TRACE("sta up\n");
  setWifiPower(false);
  staLostAt = staUpAt = 0;
  if (wifiSsid.length()) {
    WiFi.begin(wifiSsid.c_str(), wifiPass.c_str());
    staRetryAt = millis();
  }
  if (ap) startAp();  // a phone can connect straight away
  else startScan();   // Bluetooth now shares the radio with WiFi
  wifiChangedAt = millis() | 1;
}

static void wifiStop() {
  if (!wifiRunning || !wifiMaySwitch()) return;
  wifiRunning = false;
  if (udpOn) {
    udp.stop();
    udpOn = false;
  }
  if (mdnsOn) {
    MDNS.end();
    mdnsOn = false;
  }
  if (apOn) {
    apOn = false;
    dns.stop();
  }
  staLostAt = staUpAt = 0;
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  startScan();  // Bluetooth gets the whole radio again
  wifiChangedAt = millis() | 1;
}

static bool wifiWanted(uint32_t now) { return wifiMode == 2 || (wifiUntil && (int32_t)(wifiUntil - now) > 0); }

// ------------------------------------------------------------ the screen ----

// Name for a device added on the screen: its Bluetooth name, or the type and a number
static String defaultName(const Seen& s) {
  if (s.name[0]) return String(s.name);
  // in the screen's language at the time: the user can rename it on the web page
  const char* t = s.recordType == vble::REC_BMS             ? scr::tr("Battery")
                  : s.recordType == vble::REC_ORION_XS      ? "Orion XS"
                  : s.recordType == vble::REC_DCDC          ? "Orion-Tr"
                  : s.recordType == vble::REC_BATTERY_MONITOR ? "SmartShunt"
                  : s.recordType == vble::REC_SOLAR         ? "Solar"
                                                            : "Victron";
  int n = 1;
  for (auto& d : devices) n += d.rt == s.recordType;
  return s.recordType == vble::REC_BATTERY_MONITOR && n == 1 ? String(t) : String(t) + " " + n;
}

// The demo mode (demoOn, above): the screen shows made-up devices and history (demo.h). Only the
// screen: NMEA 2000, the Cerbo, the warnings, the alarm and the history go on with the real devices.
static scr::Dev demoView[10];
static int demoN = 0;

static bool ttgCalmOk = false;  // the time to go, calmer (scr::TtgCalm)
static double ttgCalm = 0;

static void actDemo(bool on) {
  demoOn = on;
  prefs.putBool("demo", on);
  Serial.printf("Demo %s\n", on ? "on" : "off");
}

// The device heard as mac, and whether key fits what it sends: nullptr, or what is wrong
static const char* checkHeard(uint64_t mac, const uint8_t key[16], Seen& s) {
  bool have = false;
  {
    std::lock_guard<std::mutex> lock(seenMutex);
    for (auto& x : seen)
      if (x.mac == mac && x.samples.count) {
        s = x;
        have = true;
      }
  }
  if (!have) return "The device is not heard right now. Bring the screen closer.";
  if (s.raw[7] != key[0]) return "The key does not belong to this device. Copy it again in VictronConnect.";
  if (!vble::keyFits(key, s.samples, aesCtr)) return "The key does not fit what the device sends. Check it in VictronConnect.";
  return nullptr;
}

static const char* actAdd(uint64_t mac, const uint8_t key[16]) {
  if (demoOn) return "End the demo first.";
  Device* d = findDevice(mac);
  if (!d && devices.size() >= MAX_DEVICES) return "The screen handles at most 16 devices.";
  static Seen s;
  if (const char* err = checkHeard(mac, key, s)) return err;
  if (!d) {
    devices.emplace_back();
    d = &devices.back();
    d->mac = mac;
    d->instance = freeInstance();
  }
  memcpy(d->key, key, 16);
  d->wrongKey = false;
  if (!d->name.length()) d->name = defaultName(s);
  d->rt = s.recordType;
  saveDevices();
  return nullptr;
}

// A broken unit changed for a new one of the same kind: the new one takes the old one's place, with its
// name, its NMEA 2000 instance (so the plotters go on showing it as before) and what it charges. Only the
// MAC address and the key change. On the Cerbo the new one is a new device (the Cerbo knows them by MAC).
static const char* replaceDevice(size_t i, uint64_t mac, const uint8_t key[16]) {
  if (demoOn) return "End the demo first.";
  if (i >= devices.size()) return "The device is not there any more.";
  if (devices[i].mac == mac) return "That is the same unit. Choose the new one.";
  if (findDevice(mac)) return "That device is already added. Delete it first, or choose another.";
  static Seen s;
  if (const char* err = checkHeard(mac, key, s)) return err;
  Device& d = devices[i];
  if (d.rt && s.recordType != d.rt) return "The new device is another kind. Add it as a new device instead.";
  Serial.printf("Replaced %s: %s -> %s\n", d.name.c_str(), macText(d.mac, true).c_str(), macText(mac, true).c_str());
  d.mac = mac;
  memcpy(d.key, key, 16);
  d.rt = s.recordType;
  d.psu = false;  // found again from what the new one sends
  d.wrongKey = false;
  d.lastN2k = d.lastSent = d.lastOk = 0;
  d.pgns = 0;
  d.dec = vble::Decoded();
  d.plainLen = 0;
  d.values = "{}";
  d.role = "";
  d.cerbo = d.product = "";
  saveDevices();
  return nullptr;
}
static const char* actReplace(int i, uint64_t mac, const uint8_t key[16]) {
  return i < 0 ? "The device is not there any more." : replaceDevice((size_t)i, mac, key);
}

static void actDelete(int i) {
  if (demoOn || i < 0 || i >= (int)devices.size()) return;
  devices.erase(devices.begin() + i);
  saveDevices();
}

static void actWifi(uint8_t m) {
  uint32_t now = millis();
  wifiMode = m == 2 ? 2 : 0;
  wifiUntil = m == 1 ? (now + WIFI_TEMP_MS) | 1 : 0;
  prefs.putUChar("wifimode", wifiMode);
  backupDirtyAt = millis() | 1;
}

static void actN2k(bool on) {
  prefs.putBool("n2k", on);
  restartAt = millis() + 800;
}

// The screen opened the backup page: look for a card again
static void actBackupLook() {
  if (!sdOk) sdMount();
  sdRead();
  if (sdOk && sdInfo.state == 1 && !devices.empty()) sdWrite();  // a new card: a backup on it at once
}
static void actCharges(int i, uint8_t c) {
  if (demoOn || i < 0 || i >= (int)devices.size()) return;
  devices[i].charges = c == scr::CH_OTHER ? scr::CH_OTHER : scr::CH_SERVICE;
  saveDevices();
}
static const char* actBackupSave() {
  if (demoOn) return "End the demo first.";
  if (devices.empty()) return "There are no devices to save yet.";
  return sdWrite();
}
static const char* actBackupRestore() {
  if (demoOn) return "End the demo first.";
  if (!sdMount()) return "No SD card";
  File f = SD_MMC.open(backup::FILE_NAME, "r");
  if (!f) return "There is no backup on the SD card";
  String s = f.size() <= backup::MAX_SIZE ? f.readString() : String();
  f.close();
  return restoreBackup(s.c_str(), s.length());
}

static scr::Dev view[MAX_DEVICES];  // the screen's view of the devices, made in serviceScreen()
static int viewN = 0;

// ------------------------------------------------------------ the history ----
// The flash area the partition table calls "spiffs" (3.4 MB), not used by anything else
struct PartitionFlash : hist::Flash {
  const esp_partition_t* p = nullptr;
  uint32_t size() override { return p ? p->size : 0; }
  bool read(uint32_t o, void* b, size_t n) override { return esp_partition_read(p, o, b, n) == ESP_OK; }
  bool write(uint32_t o, const void* b, size_t n) override { return esp_partition_write(p, o, b, n) == ESP_OK; }
  bool erase(uint32_t o) override { return esp_partition_erase_range(p, o / 4096 * 4096, 4096) == ESP_OK; }
  // "histhead2": records of 40 bytes; the 24-byte ones of 1.0.5 (a few minutes at most) are left behind
  int32_t loadHead() override { return prefs.getInt("histhead2", -1); }
  void saveHead(int32_t s) override { prefs.putInt("histhead2", s); }
};
static PartitionFlash histFlash;

static void historyBegin() {
  histFlash.p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, nullptr);
  if (histFlash.p) hist::begin(&histFlash);
  Serial.printf("History: %s, %u records\n", histFlash.p ? "ok" : "no flash area", (unsigned)hist::count());
}

static ann::Watch annWatch;  // what the voice has said, and the low state of charge alarm
static uint8_t alarmSoc = 20;
static uint8_t alarmStart = 120;  // the starter battery's alarm, tenths of a volt; 0 = off

static void actSay() {
  ann::acknowledge(annWatch);  // a tap on the overview also silences the alarm
  ann::Out o;
  if (demoOn) ann::status(demoView, demoN, o);  // what the screen shows
  else ann::status(view, viewN, o);
  voiceSay(o.ids, o.n);
}

// ---------------------------------------------------- the WiFi menu ----

static screen::WifiNet nets[16];
static int netsN = 0;
static bool scanWanted = false, scanning = false;

static void actWifiScan() {
  scanWanted = true;
  if (!wifiWanted(millis())) actWifi(1);  // a search needs WiFi: on for a while
}

// Runs the search the screen asked for, and collects what it found, strongest first
static void serviceScan() {
  if (scanWanted && wifiRunning && WiFi.scanComplete() != WIFI_SCAN_RUNNING) {
    WiFi.scanDelete();
    scanning = WiFi.scanNetworks(true) == WIFI_SCAN_RUNNING;
    scanWanted = false;
  }
  if (!scanning) return;
  int r = WiFi.scanComplete();
  if (r == WIFI_SCAN_RUNNING) return;
  scanning = false;
  netsN = 0;
  for (int i = 0; i < r; i++) {
    String ssid = WiFi.SSID(i);
    if (ssid.isEmpty() || ssid.length() > 32) continue;
    int k = 0;
    while (k < netsN && strcmp(nets[k].ssid, ssid.c_str())) k++;
    int8_t rssi = (int8_t)WiFi.RSSI(i);
    if (k < netsN) {  // the same network twice: keep the stronger
      if (rssi > nets[k].rssi) nets[k].rssi = rssi;
      continue;
    }
    if (netsN == 16) {
      if (rssi <= nets[15].rssi) continue;
      k = 15;
    } else {
      k = netsN++;
    }
    snprintf(nets[k].ssid, sizeof(nets[k].ssid), "%s", ssid.c_str());
    nets[k].rssi = rssi;
    nets[k].open = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
  }
  if (r >= 0) WiFi.scanDelete();
  std::sort(nets, nets + netsN, [](const screen::WifiNet& a, const screen::WifiNet& b) { return a.rssi > b.rssi; });
}

static const char* actWifiJoin(const char* ssid, const char* pass) {
  size_t sl = strlen(ssid), pl = strlen(pass);
  if (!sl || sl > 32) return "Choose a network.";
  if (pl && (pl < 8 || pl > 63)) return "The WiFi password must have 8-63 characters.";
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  wifiSsid = ssid;
  wifiPass = pass;
  uint32_t now = millis();
  if (wifiRunning) {  // try the new network now
    WiFi.disconnect();
    WiFi.begin(wifiSsid.c_str(), wifiPass.c_str());
    staRetryAt = now;
    staLostAt = now | 1;
  } else if (!wifiWanted(now)) {
    actWifi(1);  // on for a while; wifiStart() joins the network
  }
  return nullptr;
}

static const char* actUpdCheck() {
  if (wifiSsid.isEmpty()) return "Choose a network with internet first.";
  netupd::checkNow();  // restarts in a moment
  return nullptr;
}

static const char* actUpdInstall() {
  if (!netupd::install()) return "No newer version is known. Check for updates first.";
  return nullptr;
}

// The board's RGB LED (a WS2812 on GPIO 42, as in Freenove's examples for the FNK0104S). Nothing
// drove its data line, so noise at power-on could leave it lit in some colour (often blue). Sent
// "off" first thing; the line is then held low and it stays dark.
constexpr uint8_t RGB_LED_PIN = 42;

// What the update does, on its screen
static void updProgress(uint8_t step, int done, int total, const char* version) {
  char t[96];
  switch (step) {
    case 0: screen::updateStep(scr::tr("Connecting to the WiFi …"), -1); break;
    case 1: screen::updateStep(scr::tr("Looking online …"), -1); break;
    case 2: {
      int pct = total > 0 ? (int)(done * 100LL / total) : 0;
      snprintf(t, sizeof(t), scr::tr("Downloading %s · %d %%"), version, pct);
      screen::updateStep(t, total > 0 ? (float)done / total : -1);
      break;
    }
    default: screen::updateStep(scr::tr("Installed. Restarting …"), 1); break;
  }
}

void setup() {
  rgbLedWrite(RGB_LED_PIN, 0, 0, 0);
  Serial.begin(115200);
#ifdef BOOT_TRACE
  delay(1500);  // time for the host to reopen the port
#endif
  TRACE("boot heap=%u psram=%u\n", (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getFreePsram());
  loadConfig();
  TRACE("loadConfig\n");
  wifiMode = prefs.getUChar("wifimode", 0) == 2 ? 2 : 0;
  demoOn = prefs.getBool("demo", false);
  scr::lang = prefs.getUChar("lang", scr::LANG_EN);
  if (scr::lang >= scr::LANG_COUNT) scr::lang = scr::LANG_EN;
  // the colours: saved as a theme since 1.5.0, as day or night before
  uint8_t theme = prefs.isKey("theme") ? prefs.getUChar("theme") : prefs.getBool("night", false) ? screen::T_NIGHT : screen::T_DAY;
  screen::begin(prefs.getUChar("bright", 70), prefs.getBool("flip", false), prefs.getBool("voice", true),
                prefs.getUChar("volume", 70), theme, prefs.getUChar("sleep", 5),
                prefs.getUChar("idle", 10), alarmSoc = prefs.getUChar("alarmsoc", 20),
                alarmStart = prefs.getUChar("startalarm", 120));
  screen::message(scr::tr("Starting"), 0.15f);
  historyBegin();
  TRACE("screen ok\n");
  voiceBegin();
  TRACE("voice ok\n");
  voiceVolume(prefs.getBool("voice", true), prefs.getUChar("volume", 70));
  if (devices.empty()) wifiUntil = (millis() + WIFI_TEMP_MS) | 1;  // nothing added yet: the web page is ready
  if (cerboManual.length() && cerboIp.fromString(cerboManual)) cerboKnown = true;

  WiFi.persistent(false);
  WiFi.setHostname(HOSTNAME);
  {
    // The MAC straight from the chip: starting WiFi and stopping it again right away made the
    // ESP32-S3 crash when WiFi was started the next moment (seen on the FNK0104S)
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    char id[13];
    snprintf(id, sizeof id, "%02x%02x%02x%02x%02x%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    gwId = id;
  }
  // the SD card: a backup on it if it has none of this display's, or an older one
  if (sdMount()) {
    sdRead();
    if (!devices.empty() && (sdInfo.state == 1 || (sdInfo.state == 2 && !sdInfo.same && !sdInfo.foreign))) sdWrite();
    Serial.printf("Backup on the SD card: %s\n", sdInfo.state == 2 ? (sdInfo.same ? "up to date" : "another") : "none");
  }
  TRACE("sd\n");
  Network.begin();  // the TCP/IP stack, for the web server, without starting WiFi
  setupWeb();
  TRACE("net + web\n");
  // The web page asked to check for or install an update, and the display restarted for it. WiFi
  // may have been on only for a while, so it is switched on again, first on the home network
  // alone (it must reach GitHub), then also as our own network so the page can be opened again.
  uint8_t upd = netupd::pending();
  if (upd && wifiSsid.length()) {
    updateBoot = true;
    wifiUntil = (millis() + WIFI_TEMP_MS) | 1;
    screen::updateBegin(upd == 2);  // its own screen, moving all the time
    netupd::onProgress(updProgress);
  }
  if (wifiWanted(millis())) {
    wifiStart();
    // GitHub needs memory that Bluetooth takes, so before Bluetooth starts
    if (wifiSsid.length() && (wifiMode == 2 || updateBoot)) netupd::atStart(updateBoot ? 20000 : 12000);
    else if (upd) netupd::atStart(0);  // no home network to use: clears the request and says why
    if (updateBoot) {
      updateBoot = false;
      if (wifiMode != 2) startAp();
    }
  } else if (upd) {
    netupd::atStart(0);  // no home network to use: clears the request and says why
  }
  screen::updateEnd();
  netupd::onProgress(nullptr);
  if (upd) screen::showWifi();  // the answer, or why it failed (an install that worked restarted)
  NimBLEDevice::init("");
  TRACE("ble init\n");
  bleUp = true;
  startScan();
  screen::message(scr::tr("Bluetooth on, listening for devices …"), 0.85f);
  if (n2kOn) startN2k();
  TRACE("setup done\n");
  Serial.printf("\nSpruce Hill Victron Bridge %s, %u devices\n", FW_VERSION, (unsigned)devices.size());
}

// Serial console (diagnostics without the web page): n = NMEA 2000 on, o = off, s = status,
// d = demo mode on or off, t = timings (T: and start them over).
// While NMEA 2000 is on, a status line is also printed every 5 s.
static void serialTimes(bool reset);  // below, beside loop()

static void serialStatus() {
  uint32_t now = millis();
  Serial.printf("[%lus] wifi %s ssid=%s ip=%s gw=%s rssi=%d ap=%d heap=%u\n", (unsigned long)(now / 1000),
                WiFi.status() == WL_CONNECTED ? "ok" : "down", WiFi.SSID().c_str(),
                WiFi.localIP().toString().c_str(), WiFi.gatewayIP().toString().c_str(), WiFi.RSSI(), apOn,
                (unsigned)ESP.getFreeHeap());
  if (!n2kOn) {
    Serial.println("  n2k off (send n to switch it on)");
    return;
  }
  n2kBus.tick();
  int nodes = 0;
  for (auto& h : heardNodes)
    if (h.count && now - h.last < 60000) nodes++;
  Serial.printf("  n2k state=%d txErr=%u rxErr=%u busErr=%u txOk=%u waiting=%u addr=%u sent=%u nodes=%d",
                (int)n2kBus.state, (unsigned)n2kBus.txErrors, (unsigned)n2kBus.rxErrors,
                (unsigned)n2kBus.busErrors, (unsigned)n2kBus.txOk, (unsigned)n2kBus.waiting,
                (unsigned)n2kBus.GetN2kSource(), (unsigned)n2kSent, nodes);
#if defined(N2K_ESP32_REG)
  Serial.printf(" kicks=%u", (unsigned)n2kBus.kicks);
#endif
  Serial.println();
  for (auto& h : heardNodes)
    if (h.count && now - h.last < 60000)
      Serial.printf("    node %u: %u msgs, last pgn %u\n", h.src, (unsigned)h.count, (unsigned)h.lastPgn);
}

static void serviceSerial() {
  while (Serial.available()) {
    int c = Serial.read();
    if (c == 'n' || c == 'o') {
      prefs.putBool("n2k", c == 'n');
      Serial.printf("NMEA 2000 %s, restarting\n", c == 'n' ? "on" : "off");
      restartAt = millis() + 500;
    } else if (c == 's') {
      serialStatus();
    } else if (c == 'b') {  // the alarm's beep, to try the speaker
      uint8_t b = V_BEEP;
      voiceSay(&b, 1, true);
      Serial.println("beep");
    } else if (c == 't' || c == 'T') {  // timings; T also starts them over
      serialTimes(c == 'T');
    } else if (c == 'd') {  // the demo mode on or off
      actDemo(!demoOn);
      screen::redraw();
    } else if (c == 'w' || c == 'x') {  // w = WiFi on for 30 min, x = off (as on the screen)
      actWifi(c == 'w' ? 1 : 0);
      Serial.printf("WiFi %s\n", c == 'w' ? "on" : "off");
    }
  }
  static uint32_t last = 0;
  if (n2kOn && millis() - last > 5000) {
    last = millis();
    serialStatus();
  }
}

// The screen's view of every device: values, and whether it is heard at all
static void serviceScreen() {
  static String names[MAX_DEVICES];
  static uint64_t macs[MAX_DEVICES];
  static screen::Info info;
  static String ip;
  uint32_t now = millis();
  int n = 0;
  for (auto& d : devices) {
    if (n >= (int)MAX_DEVICES) break;
    scr::Dev& v = view[n];
    names[n] = d.name.length() ? d.name : d.product.length() ? d.product : macText(d.mac, true);
    v = scr::Dev();
    v.name = names[n].c_str();
    v.rt = d.rt;
    v.age = d.lastOk ? now - d.lastOk : scr::NEVER;
    v.wrongKey = d.wrongKey;
    v.charges = d.charges;
    macs[n] = d.mac;
    if (d.lastOk) {
      v.dec = &d.dec;
      v.plain = d.plain;
      v.plainLen = d.plainLen;
    }
    {
      std::lock_guard<std::mutex> lock(seenMutex);
      for (auto& s : seen)
        if (s.mac == d.mac && s.last) {
          v.heard = now - s.last;
          v.rssi = s.rssi;
          // heard lately, but no instant readout for a long time: switched off in the device
          v.readoutOff = v.heard < 10000 && (!s.lastReadout || now - s.lastReadout > 30000);
          if (!v.rt && s.lastReadout) v.rt = s.recordType;
        }
    }
    n++;
  }
  viewN = n;
  // the voice: new faults and a falling state of charge, once each
  static uint32_t watchAt = 0;
  if (now - watchAt > 1000) {
    watchAt = now;
    ann::Out o;
    annWatch.alarmLevel = alarmSoc;
    ann::watch(annWatch, view, macs, n, now > 25000, o);
    ann::socAlarm(annWatch, view, n, now, now > 25000, o);
    annWatch.startLevel = alarmStart;
    ann::startAlarm(annWatch, view, n, now, now > 25000, o);
    voiceSay(o.ids, o.n, true);  // the alarm's beep even with the voice off
    // the time to go on the overview, calmer: of what the screen shows (the demo's in the demo)
    {
      static scr::TtgCalm calm;
      scr::Shunt shown = demoOn && demoN ? scr::shunt(demoView, demoN) : scr::shunt(view, n);
      double c = calm.update(shown.hasTtg && shown.hasA && shown.amps < 0, shown.ttg, now);
      ttgCalmOk = !isnan(c), ttgCalm = c;
    }
    // the history: what the overview shows, once a second
    if (histFlash.p) {
      scr::Shunt sh = scr::shunt(view, n);
      scr::Motor mo = scr::motor(view, n);
      float soc = sh.valid ? (float)sh.soc : NAN, v = sh.hasV ? (float)sh.volts : NAN, a = sh.hasA ? (float)sh.amps : NAN;
      float eng = mo.liveUnits ? (mo.hasA && !mo.engineOff ? (float)mo.amps : 0.0f) : NAN;
      float start = sh.hasStarter ? (float)sh.starterV : NAN;  // only from the SmartShunt's aux input
      float pv = NAN;  // all solar chargers together, W
      for (int i = 0; i < n; i++) {
        double w;
        if (view[i].rt == vble::REC_SOLAR && scr::live(view[i]) && scr::get(view[i], "/Yield/Power", w))
          pv = (isnan(pv) ? 0 : pv) + (float)w;
      }
      hist::feed(now, unixNow(), soc, v, a, eng, start, pv);
    }
    // a dark screen lights up for something new: an alarm, a low battery, the engine charging
    static scr::Level wasWorst = scr::L_OK;
    static bool wasCharging = false;
    scr::Level worst = scr::L_OK;
    for (int i = 0; i < n; i++) {
      scr::Level l = scr::summary(view[i]).level;
      if (l > worst) worst = l;
    }
    bool charging = scr::motor(view, n).charging;
    if (o.n || (worst >= scr::L_WARN && worst > wasWorst) || (charging && !wasCharging)) screen::wake();
    wasWorst = worst;
    wasCharging = charging;
  }
  bool sta = WiFi.status() == WL_CONNECTED;
  ip = sta ? WiFi.localIP().toString() : String("");
  info.fw = FW_VERSION;
  info.staOk = sta;
  info.staSsid = wifiSsid.c_str();
  snprintf(info.ip, sizeof(info.ip), "%s", ip.c_str());
  info.apOn = apOn;
  info.apSsid = AP_SSID;
  info.apPass = AP_PASS;
  info.host = HOSTNAME;
  info.n2kOn = n2kOn;
  info.n2kHeard = n2kHeardAt && now - n2kHeardAt < 30000;
  info.n2kSent = n2kSent;
  info.cerboOk = cerboOnline();
  info.cerboUsed = cerboKnown || cerboManual.length();
  info.wifiMode = wifiMode == 2 ? 2 : wifiUntil ? 1 : 0;
  info.wifiMinutes = wifiUntil && (int32_t)(wifiUntil - now) > 0 ? (wifiUntil - now + 59999) / 60000 : 0;
  info.voiceOk = voiceOk();

  // Victron devices in range that have not been added, strongest first
  static screen::Near near[12];
  int nn = 0;
  {
    std::lock_guard<std::mutex> lock(seenMutex);
    for (auto& s : seen) {
      if (!s.mac || now - s.last > 60000 || findDevice(s.mac)) continue;
      screen::Near x;
      x.mac = s.mac;
      x.rt = s.lastReadout ? s.recordType : 0;
      x.rssi = s.rssi;
      x.readout = s.lastReadout && now - s.lastReadout < 30000;
      snprintf(x.name, sizeof(x.name), "%s", s.name);
      int i = nn < 12 ? nn++ : 11;
      if (i == 11 && nn == 12 && near[11].rssi >= x.rssi) continue;
      near[i] = x;
      for (; i > 0 && near[i].rssi > near[i - 1].rssi; i--) std::swap(near[i], near[i - 1]);
    }
  }
  info.near = near;
  info.nearN = nn;

  serviceScan();
  info.staWanted = wifiSsid.length() > 0;
  info.nets = nets;
  info.netsN = netsN;
  info.scanning = scanning || scanWanted;
  static netupd::State up;
  up = netupd::state();
  info.inet = up.inet;
  info.latest = up.latest;
  info.newer = up.newer;
  info.updAgeS = up.ageS;
  info.updErr = up.err;
  info.unixNow = unixNow();
  info.histCount = hist::count();
  info.socAlarm = annWatch.alarmOn;
  info.socAlarmAcked = annWatch.alarmAcked;
  info.startAlarm = annWatch.startOn;
  info.startAlarmAcked = annWatch.startAcked;
  info.demo = demoOn;
  info.ttgCalmOk = ttgCalmOk, info.ttgCalm = ttgCalm;
  info.sd = sdInfo.state;
  info.sdDevices = sdInfo.devices;
  info.sdSaved = sdInfo.saved;
  info.sdSame = sdInfo.same;
  info.sdForeign = sdInfo.foreign;
  info.realDevices = (int)devices.size();
  static uint32_t demoAt = 0;
  if (demoOn && (now - demoAt >= 500 || !demoN)) {
    demoAt = now;
    demoN = demo::devices(now, demoView, 10);
  }

  static screen::Actions act;
  act.addDevice = actAdd;
  act.replaceDevice = actReplace;
  act.deleteDevice = actDelete;
  act.wifi = actWifi;
  act.n2k = actN2k;
  act.say = actSay;
  act.wifiScan = actWifiScan;
  act.wifiJoin = actWifiJoin;
  act.updCheck = actUpdCheck;
  act.updInstall = actUpdInstall;
  act.demo = actDemo;
  act.backupLook = actBackupLook;
  act.charges = actCharges;
  act.backupSave = actBackupSave;
  act.backupRestore = actBackupRestore;
  act.factoryReset = factoryReset;
  if (demoOn) screen::service(demoView, demoN, info, act);
  else screen::service(view, n, info, act);
  screen::Ui u;
  if (screen::settingsChanged(u)) {
    prefs.putUChar("bright", u.bright);
    prefs.putBool("flip", u.flip);
    prefs.putBool("voice", u.voice);
    prefs.putUChar("volume", u.volume);
    prefs.putUChar("theme", u.theme);
    prefs.putBool("night", screen::themeDark(u.theme));  // for an older version, if one is put back
    prefs.putUChar("lang", scr::lang);
    prefs.putUChar("sleep", u.sleepMin);
    prefs.putUChar("idle", u.idleTenths);
    prefs.putUChar("alarmsoc", u.alarmSoc);
    prefs.putUChar("startalarm", u.startTenths);
    backupDirtyAt = millis() | 1;
    alarmSoc = u.alarmSoc;
    alarmStart = u.startTenths;
    voiceVolume(u.voice, u.volume);
  }
}

// How long the parts of loop() take, for the serial console (t): the longest and the average
struct LoopPart {
  const char* name;
  uint32_t maxUs, sumUs;
};
static LoopPart parts[] = {{"wifi", 0, 0},  {"web", 0, 0},    {"cerbo", 0, 0},  {"devices", 0, 0},
                           {"clock", 0, 0}, {"screen", 0, 0}, {"n2k", 0, 0},    {"serial", 0, 0},
                           {"update", 0, 0}, {"ble", 0, 0}};
static uint32_t loopsTimed = 0, loopMaxUs = 0;
#define TIMED(i, ...)                                   \
  do {                                                  \
    uint32_t _t = micros();                             \
    __VA_ARGS__;                                        \
    uint32_t _d = micros() - _t;                        \
    if (_d > parts[i].maxUs) parts[i].maxUs = _d;       \
    parts[i].sumUs += _d;                               \
  } while (0)

static void serialTimes(bool reset) {
  char t[160];
  screen::stats(t, sizeof(t), reset);
  Serial.println(t);
  uint32_t k = loopsTimed ? loopsTimed : 1;
  Serial.printf("loop: %u rounds, longest %u ms; longest/average per part:", (unsigned)loopsTimed,
                (unsigned)(loopMaxUs / 1000));
  for (auto& p : parts) Serial.printf(" %s %u ms/%u us", p.name, (unsigned)(p.maxUs / 1000), (unsigned)(p.sumUs / k));
  Serial.printf("\nheap %u (smallest %u), psram %u\n", (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap(),
                (unsigned)ESP.getFreePsram());
  if (reset) {
    for (auto& p : parts) p.maxUs = p.sumUs = 0;
    loopsTimed = loopMaxUs = 0;
  }
}

void loop() {
  uint32_t now = millis(), loopStart = micros();
#ifdef BOOT_TRACE
  static uint32_t loops = 0;
  if (loops < 3 || (loops % 500) == 0) TRACE("loop %u heap=%u\n", (unsigned)loops, (unsigned)ESP.getFreeHeap());
  loops++;
#endif
  if (restartAt && (int32_t)(now - restartAt) > 0) {
    if (eraseAtRestart) {
      // the history's flash area (a few seconds, a block at a time), then every saved setting
      Serial.println("Factory reset: erasing");
      if (histFlash.p)
        for (uint32_t o = 0, size = histFlash.p->size / 4096 * 4096; o < size;) {
          uint32_t n = size - o < 65536 ? size - o : 65536;
          esp_partition_erase_range(histFlash.p, o, n);
          o += n;
          delay(1);
        }
      prefs.clear();
      Preferences p;
      p.begin("netupd", false);
      p.clear();
      p.end();
    }
    ESP.restart();
  }

  if (wifiWanted(now)) {
    TIMED(0, wifiStart(); if (wifiRunning) {
      serviceWifi();
      if (apOn) dns.processNextRequest();
    });
    // a phone on our network, or the page open: keep WiFi on a while longer
    if (wifiUntil && ((apOn && WiFi.softAPgetStationNum()) || (webAt && now - webAt < 60000)) &&
        (int32_t)(wifiUntil - now) < 300000)
      wifiUntil = (now + 300000) | 1;
  } else {
    wifiUntil = 0;
    TIMED(0, wifiStop());
  }
  if (wifiRunning) TIMED(1, server.handleClient());

  if (udpOn) {
    TIMED(2, receiveAcks();
          if (cerboManual.isEmpty() && cerboKnown && now - lastAck > CERBO_LOST_MS) cerboKnown = false;  // look again
          if (!lastHello || now - lastHello > HELLO_INTERVAL_MS) {
            lastHello = now ? now : 1;
            sendHello();
          });
  }
  TIMED(3, serviceDevices());
  TIMED(4, serviceClock());
  TIMED(5, serviceScreen());
  TIMED(6, serviceN2k());
  TIMED(7, serviceSerial());
  TIMED(8, netupd::service(WiFi.status() == WL_CONNECTED));
  serviceBackup();
  {
    uint32_t d = micros() - loopStart;
    loopsTimed++;
    if (d > loopMaxUs) loopMaxUs = d;
  }

  static uint32_t scanCheck = 0;
  if (now - scanCheck > 5000) {
    scanCheck = now;
    if (bleUp && !Update.isRunning() && !NimBLEDevice::getScan()->isScanning()) TIMED(9, startScan());
    static bool told = false;
    if (WiFi.status() == WL_CONNECTED && !told) {
      told = true;
      Serial.printf("WiFi ok: http://%s/  or  http://%s.local/\n", WiFi.localIP().toString().c_str(), HOSTNAME);
    }
  }
  delay(2);
}
