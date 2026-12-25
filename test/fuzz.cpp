// Random and broken inputs into everything that takes data from outside: the Bluetooth decoder, the
// screen model and every page drawn with random devices and touches, the backup file, a history
// partition full of rubbish, version strings, the key repair, the voice. Built with the address and
// undefined behaviour sanitizers, so a read or write out of bounds stops it at once.
//   sh test/fuzz.sh [seconds]
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <chrono>
#include <random>
#include <string>
#include <vector>

#include <LovyanGFX.hpp>

#include "announce.h"
#include "backup.h"
#include "demo.h"
#include "history.h"
#include "key_match.h"
#include "screen_draw.h"
#include "version_cmp.h"

static std::mt19937_64 R(12345);
static uint32_t rnd(uint32_t n) { return n ? (uint32_t)(R() % n) : 0; }
static bool coin(int in = 2) { return rnd(in) == 0; }

static double oddValue() {
  switch (rnd(10)) {
    case 0: return NAN;
    case 1: return INFINITY;
    case 2: return -INFINITY;
    case 3: return 1e300;
    case 4: return -1e300;
    case 5: return 0;
    case 6: return (double)(int32_t)R();
    case 7: return 4294967295.0;
    default: return ((double)(R() % 2000000) - 1000000) / 1000.0;
  }
}
static float oddFloat() { return (float)oddValue(); }

static void randomBytes(uint8_t* p, size_t n) {
  int style = rnd(4);
  for (size_t i = 0; i < n; i++) p[i] = style == 0 ? 0xFF : style == 1 ? 0 : (uint8_t)R();
  if (style < 2)
    for (int k = rnd(4); k--;) p[rnd(n ? n : 1) % (n ? n : 1)] = (uint8_t)R();
}

static void randomText(char* s, size_t n) {
  size_t len = rnd(n);
  for (size_t i = 0; i < len; i++) {
    uint8_t c;
    switch (rnd(4)) {
      case 0: c = (uint8_t)(0x80 + rnd(0x40)); break;  // a stray UTF-8 continuation byte
      case 1: c = (uint8_t)(0xC0 + rnd(0x30)); break;  // the start of one, maybe without the rest
      default: c = (uint8_t)(' ' + rnd(95));
    }
    s[i] = (char)c;
  }
  s[len] = 0;
}

// ---- the decoder and the screen model
static const uint8_t TYPES[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 0x0F, 0x0A, 0x02, 0x08, 0xFF};

struct Holder {
  vble::Decoded dec;
  uint8_t plain[32];
  char name[40];
  bool psu = false;
};

static void randomDev(scr::Dev& d, Holder& h) {
  uint8_t rt = TYPES[rnd(sizeof(TYPES))];
  size_t len = rnd(33);
  randomBytes(h.plain, sizeof(h.plain));
  h.dec = vble::Decoded();
  bool ok = vble::decode(rt, h.plain, len, h.psu, h.dec);
  randomText(h.name, sizeof(h.name));
  d = scr::Dev();
  d.name = h.name;
  d.rt = rt;
  static const uint32_t AGES[] = {0, 1500, 19999, 20001, 7 * 60000, 0xFFFFFFFE, scr::NEVER};
  d.age = AGES[rnd(7)];
  d.heard = coin() ? d.age : AGES[rnd(7)];
  d.wrongKey = coin(6);
  d.readoutOff = coin(6);
  d.rssi = (int8_t)R();
  d.dec = ok || coin() ? &h.dec : nullptr;
  d.plain = coin(5) ? nullptr : h.plain;
  d.plainLen = (uint8_t)len;
  d.charges = (uint8_t)rnd(3);  // 2 is not a valid choice: an old setting from a newer firmware
}

static uint64_t decodes = 0;
static void fuzzDecoder() {
  uint8_t raw[48];
  randomBytes(raw, sizeof(raw));
  if (coin()) raw[0] = 0x10;
  vble::Header h;
  if (vble::parseHeader(raw, rnd(sizeof(raw) + 1), h) && h.payload) {
    vble::Decoded d;
    bool psu = coin();
    uint8_t copy[48];
    memcpy(copy, h.payload, h.payloadLen);
    vble::decode(h.recordType, copy, h.payloadLen, psu, d);
    (void)d.json();
  }
  Holder ho;
  scr::Dev d;
  randomDev(d, ho);
  (void)ho.dec.json();
  (void)scr::summary(d);
  (void)scr::battery(d);
  (void)scr::charger(d);
  char buf[128];
  scr::fmt(buf, rnd(2) ? sizeof(buf) : 1 + rnd(8), coin(4) == 0, oddValue(), rnd(5), coin() ? " A" : "");
  scr::chargerError(buf, 1 + rnd(sizeof(buf)), (int)R());
  scr::offReason(buf, 1 + rnd(sizeof(buf)), (uint32_t)R());
  scr::bmsError(buf, 1 + rnd(sizeof(buf)), (int)R());
  (void)scr::stateText((int)(R() % 300) - 20);
  (void)vble::typeName((uint8_t)R());
  decodes++;
}

// many devices at once: the sums on the overview, the voice
static void fuzzModel() {
  static Holder hs[20];
  static scr::Dev ds[20];
  int n = rnd(21);
  for (int i = 0; i < n; i++) randomDev(ds[i], hs[i]);
  (void)scr::motor(ds, n);
  (void)scr::solar(ds, n);
  (void)scr::shore(ds, n);
  (void)scr::shunt(ds, n);
  ann::Out o;
  ann::status(ds, n, o);
  static ann::Watch w;
  static uint64_t macs[20];
  for (int i = 0; i < n; i++) macs[i] = coin(3) ? R() : i;
  static uint32_t now = 0;
  now += rnd(4) ? 1000 : rnd(1000000);
  if (coin(50)) w = ann::Watch();
  w.alarmLevel = (uint8_t)rnd(60);
  w.startLevel = (uint8_t)(coin(4) ? 0 : 100 + rnd(30));
  ann::Out o2, o3, o4;
  ann::watch(w, ds, macs, n > 16 ? 16 : n, coin(), o2);
  ann::socAlarm(w, ds, n, now, coin(), o3);
  ann::startAlarm(w, ds, n, now, coin(), o4);
  if (coin(20)) ann::acknowledge(w);
  scr::TtgCalm t;
  uint32_t ms = (uint32_t)R();
  for (int k = 0; k < 20; k++) {
    double v = t.update(coin(), oddValue(), ms, coin() ? 300 : oddValue());
    (void)scr::ttgRounded(v);
    (void)scr::ttgRounded(oddValue());
    ms += rnd(3) ? 1000 : (uint32_t)R();
  }
}

// ---- the history: a partition with rubbish in it
struct Mem : hist::Flash {
  std::vector<uint8_t> b;
  int32_t h = -1;
  explicit Mem(size_t sectors) : b(sectors * 4096, 0xFF) {}
  uint32_t size() override { return b.size(); }
  bool read(uint32_t o, void* p, size_t n) override {
    if ((size_t)o + n > b.size()) { fprintf(stderr, "history read past the end: %u+%zu\n", o, n); abort(); }
    memcpy(p, &b[o], n);
    return true;
  }
  bool write(uint32_t o, const void* p, size_t n) override {
    if ((size_t)o + n > b.size()) { fprintf(stderr, "history write past the end: %u+%zu\n", o, n); abort(); }
    for (size_t i = 0; i < n; i++) b[o + i] &= ((const uint8_t*)p)[i];
    return true;
  }
  bool erase(uint32_t o) override {
    if (o % 4096 || o >= b.size()) { fprintf(stderr, "history erase out of place: %u\n", o); abort(); }
    memset(&b[o], 0xFF, 4096);
    return true;
  }
  int32_t loadHead() override { return h; }
  void saveHead(int32_t s) override { h = s; }
};

static void fuzzHistory() {
  size_t sectors = 1 + rnd(12);
  if (coin(8)) sectors = 0;
  Mem m(sectors);
  // records that look right (a good crc) with odd values, rubbish, and blank space
  for (size_t off = 0; off + 40 <= m.b.size(); off += 40) {
    int k = rnd(4);
    if (k == 0) continue;
    hist::Rec r;
    randomBytes((uint8_t*)&r, sizeof(r));
    if (k >= 2) r.crc = hist::crc8((const uint8_t*)&r, sizeof(r) - 1);
    memcpy(&m.b[off], &r, sizeof(r));
  }
  int32_t heads[] = {-1, 0, (int32_t)sectors - 1, (int32_t)sectors, (int32_t)sectors + 5, -7, (int32_t)R()};
  m.h = heads[rnd(7)];
  hist::begin(&m);
  (void)hist::count();
  static hist::Series s;
  uint32_t ms = (uint32_t)R(), unix = coin(3) ? 0 : 1700000000 + rnd(100000000);
  for (int k = rnd(4000); k--;) {
    hist::feed(ms, unix, oddFloat(), oddFloat(), oddFloat(), oddFloat(), oddFloat(), coin() ? NAN : oddFloat());
    ms += rnd(10) ? 1000 : (uint32_t)R();
    if (unix) unix += rnd(10) ? 1 : (uint32_t)R();
  }
  for (int q = 0; q < hist::Q_COUNT; q++) {
    static const uint32_t RANGES[] = {0, 1, 300, 86400, 7 * 86400, 30 * 86400, 0xFFFFFFFF};
    int cols = (int)rnd(hist::MAX_COLS + 1);
    if (coin(10)) cols = -5;
    if (coin(10)) cols = hist::MAX_COLS + 20;
    hist::series((hist::Qty)q, RANGES[rnd(7)], coin(4) ? 0 : unix + rnd(100000) - 50000, cols, s);
    demo::series((hist::Qty)q, RANGES[rnd(6)] % (31 * 86400), coin(4) ? 0 : unix, cols, s);  // the screen's ranges
  }
  hist::begin(nullptr);
}

// ---- the backup file
static const char* GOOD =
    "{\"app\":\"victron-display\",\"v\":1,\"fw\":\"1.4.0\",\"id\":\"a0b1c2d3e4f5\",\"saved\":1798024000,"
    "\"devices\":[{\"m\":\"c0:2a:41:7e:19:d3\",\"k\":\"0123456789abcdef0123456789abcdef\",\"n\":\"SmartShunt\",\"t\":2,\"i\":0,\"c\":0},"
    "{\"m\":\"d4:5a:11:22:33:44\",\"k\":\"00112233445566778899aabbccddeeff\",\"n\":\"Orion\",\"t\":15,\"c\":1}],"
    "\"settings\":{\"lang\":1,\"ssid\":\"Marina\",\"pass\":\"secret\",\"bright\":70,\"startalarm\":120}}";

static void fuzzBackup() {
  std::string s = GOOD;
  int edits = 1 + rnd(8);
  for (int k = 0; k < edits; k++) {
    size_t at = rnd(s.size() + 1);
    switch (rnd(6)) {
      case 0: if (!s.empty() && at < s.size()) s[at] = (char)R(); break;
      case 1: s.insert(at, 1, "{}[]\",:0-e9\\u"[rnd(14)]); break;
      case 2: if (at < s.size()) s.erase(at, 1 + rnd(8)); break;
      case 3: s.resize(at); break;
      case 4: s.insert(at, std::string(rnd(200), '[')); break;
      case 5: s.insert(at, "1e999"); break;
    }
  }
  if (coin(20)) { s.assign(rnd(64), 0); for (auto& c : s) c = (char)R(); }
  // check() gets a buffer that is not ended by a 0 (from the SD card or the web)
  std::vector<char> buf(s.begin(), s.end());
  backup::Summary sm = backup::check(buf.data(), buf.size());
  if (strnlen(sm.id, sizeof(sm.id)) == sizeof(sm.id) || strnlen(sm.fw, sizeof(sm.fw)) == sizeof(sm.fw)) {
    fprintf(stderr, "backup summary without an end\n");
    abort();
  }
  JsonDocument doc;
  if (!deserializeJson(doc, buf.data(), buf.size())) (void)backup::body(doc.as<JsonVariantConst>());
}

// ---- versions and the key repair
static void fuzzVersion() {
  char a[24], b[24];
  static const char* PARTS[] = {"1", ".", "-", "10", "test", "99999999999999999999", "", "a", "..", "0"};
  for (char* s : {a, b}) {
    s[0] = 0;
    for (int k = rnd(6); k--;) strncat(s, PARTS[rnd(10)], 23 - strlen(s));
  }
  int x = netupd::compareVersions(a, b), y = netupd::compareVersions(b, a);
  if ((x > 0) != (y < 0) || (x == 0) != (y == 0)) {
    fprintf(stderr, "versions do not compare both ways: \"%s\" \"%s\" %d %d\n", a, b, x, y);
    abort();
  }
  (void)netupd::compareVersions(a, nullptr);
}

static void xorCtr(const uint8_t* key, const uint8_t* nonce, const uint8_t* in, uint8_t* out, size_t n) {
  for (size_t i = 0; i < n; i++) out[i] = in[i] ^ key[i % 16] ^ nonce[i & 1];
}
static void fuzzKey() {
  uint8_t key[16];
  randomBytes(key, 16);
  vble::Samples s;
  s.count = (uint8_t)rnd(vble::MAX_SAMPLES + 1);
  for (int i = 0; i < s.count; i++) {
    randomBytes(s.raw[i], sizeof(s.raw[i]));
    if (coin()) s.raw[i][0] = 0x10;
    s.len[i] = (uint8_t)rnd(sizeof(s.raw[i]) + 1);
  }
  vble::Alt alts[12];
  int n = rnd(13);
  for (int i = 0; i < n; i++) alts[i] = {(uint8_t)rnd(40), (uint8_t)rnd(20)};
  (void)vble::repairKey(key, alts, n, s, xorCtr);
}

// ---- every page, with random devices, settings and touches
static LGFX_Sprite spr;
static int calls = 0;
static const char* noErr() { calls++; return coin() ? nullptr : "Something went wrong"; }
static void fuzzScreen() {
  static Holder hs[14];
  static scr::Dev ds[14];
  int n = rnd(15);
  for (int i = 0; i < n; i++) randomDev(ds[i], hs[i]);
  screen::Info in;
  static char s1[40], s2[40], s3[40], s4[40], latest[24], err[60];
  randomText(s1, sizeof(s1)); randomText(s2, sizeof(s2)); randomText(s3, sizeof(s3)); randomText(s4, sizeof(s4));
  randomText(latest, sizeof(latest)); randomText(err, sizeof(err));
  in.fw = "1.4.0"; in.staOk = coin(); in.staSsid = s1; randomText(in.ip, sizeof(in.ip)); in.apOn = coin();
  in.apSsid = s2; in.apPass = s3; in.host = s4; in.wifiMode = (uint8_t)rnd(3); in.wifiMinutes = (uint16_t)R();
  in.n2kOn = coin(); in.n2kHeard = coin(); in.n2kSent = (uint32_t)R(); in.cerboOk = coin(); in.cerboUsed = coin();
  in.voiceOk = coin();
  static screen::Near near[20];
  in.nearN = rnd(21);
  for (int i = 0; i < in.nearN; i++) {
    near[i].mac = R() & 0xFFFFFFFFFFFFULL; near[i].rt = TYPES[rnd(sizeof(TYPES))]; near[i].rssi = (int8_t)R();
    near[i].readout = coin(); randomText(near[i].name, sizeof(near[i].name));
  }
  in.near = near;
  in.staWanted = coin();
  static screen::WifiNet nets[30];
  in.netsN = rnd(31);
  for (int i = 0; i < in.netsN; i++) { randomText(nets[i].ssid, sizeof(nets[i].ssid)); nets[i].rssi = (int8_t)R(); nets[i].open = coin(); }
  in.nets = nets;
  in.scanning = coin();
  in.inet = (int8_t)(rnd(3) - 1); in.latest = latest; in.newer = coin(); in.updAgeS = (uint32_t)R(); in.updErr = coin() ? "" : err;
  in.socAlarm = coin(3); in.socAlarmAcked = coin(); in.startAlarm = coin(3); in.startAlarmAcked = coin();
  in.unixNow = coin(3) ? 0 : (uint32_t)R(); in.histCount = (uint32_t)R(); in.demo = coin(4);
  in.ttgCalmOk = coin(); in.ttgCalm = oddValue();
  in.sd = (uint8_t)rnd(3); in.sdDevices = (int)rnd(40) - 2; in.sdSaved = (uint32_t)R(); in.sdSame = coin(); in.sdForeign = coin();
  in.realDevices = (int)rnd(20);

  screen::Ui ui;
  ui.page = (screen::Page)rnd(4);
  ui.view = (screen::View)rnd(10);
  ui.sel = (int)rnd(n + 4) - 2;
  ui.swap = (int)rnd(n + 4) - 2;
  ui.group = (uint8_t)rnd(7);
  ui.scroll = (int)rnd(40) - 5;
  ui.mac = R();
  randomText(ui.who, sizeof(ui.who)); randomText(ui.key, sizeof(ui.key)); randomText(ui.ssid, sizeof(ui.ssid));
  randomText(ui.pass, sizeof(ui.pass)); randomText(ui.msg, sizeof(ui.msg));
  ui.msgLevel = (scr::Level)rnd(4); ui.kb = (uint8_t)rnd(4); ui.armed = coin(); ui.confirm = (uint8_t)rnd(5);
  ui.bright = (uint8_t)rnd(101); ui.flip = coin(); ui.theme = (uint8_t)rnd(screen::T_COUNT + 1); ui.voice = coin(); ui.volume = (uint8_t)rnd(101);
  ui.sleepMin = (uint8_t)rnd(61); ui.idleTenths = (uint8_t)rnd(51); ui.alarmSoc = (uint8_t)rnd(60);
  ui.startTenths = (uint8_t)(coin(4) ? 0 : 100 + rnd(30)); ui.histQ = (uint8_t)rnd(hist::Q_COUNT); ui.histRange = (uint8_t)rnd(3);
  scr::lang = (uint8_t)rnd(scr::LANG_COUNT);

  screen::Actions a;
  a.addDevice = [](uint64_t, const uint8_t*) -> const char* { return noErr(); };
  a.replaceDevice = [](int, uint64_t, const uint8_t*) -> const char* { return noErr(); };
  a.deleteDevice = [](int) { calls++; };
  a.wifi = [](uint8_t) { calls++; };
  a.n2k = [](bool) { calls++; };
  a.say = [] { calls++; };
  a.wifiScan = [] { calls++; };
  a.wifiJoin = [](const char*, const char*) -> const char* { return noErr(); };
  a.updCheck = [] { return noErr(); };
  a.updInstall = [] { return noErr(); };
  a.demo = [](bool) { calls++; };
  a.backupLook = [] { calls++; };
  a.charges = [](int, uint8_t) { calls++; };
  a.backupSave = [] { return noErr(); };
  a.backupRestore = [] { return noErr(); };
  a.factoryReset = [] { calls++; };

  uint32_t ms = (uint32_t)R();
  for (int t = 0; t < 8; t++) {
    screen::draw(spr, ui, ds, n, in, ms);
    if (screen::pulsing()) {
      int rects[2][4];
      int k = screen::drawPulse(spr, ms + 40, rects);
      for (int i = 0; i < k; i++)
        if (rects[i][0] < 0 || rects[i][1] < 0 || rects[i][0] + rects[i][2] > screen::W || rects[i][1] + rects[i][3] > screen::H) {
          fprintf(stderr, "pulse rect off the screen\n");
          abort();
        }
    }
    // mostly on a button (the screen's own idea of where they are), sometimes anywhere
    int x = 0, y = 0, rx, ry, rw, rh;
    for (int k = 0; k < 80; k++) {
      x = (int)rnd(screen::W + 20) - 10, y = (int)rnd(screen::H + 20) - 10;
      if (coin(6) || screen::hit(x, y, rx, ry, rw, rh)) break;
    }
    if (screen::hit(x, y, rx, ry, rw, rh)) {
      if (rw <= 0 || rh <= 0 || rx < 0 || ry < 0 || rx + rw > screen::W || ry + rh > screen::H) {
        fprintf(stderr, "button off the screen: %d %d %d %d\n", rx, ry, rw, rh);
        abort();
      }
      std::vector<uint16_t> buf((size_t)rw * rh, 0x1234);
      screen::pressedLook(buf.data(), rw, rh, rx, ry, rw, rh);
    }
    screen::press(ui, x, y, ds, n, in, a);
    if (coin(4) && n) n--;  // a device deleted from the web page while its page is open
    ms += rnd(2000);
  }
  float p = coin() ? -1 : (float)oddValue();
  screen::splash(spr, s1, (uint8_t)rnd(screen::T_COUNT + 1), p);
  screen::updateScreen(spr, (uint8_t)rnd(screen::T_COUNT + 1), s1, s2, s3, p, ms);
  int rects[2][4];
  screen::updateAnim(spr, p, ms, rects);
  scr::Dev demoDevs[20];
  (void)demo::devices(ms, demoDevs, rnd(21));
}

int main(int argc, char** argv) {
  double seconds = argc > 1 ? atof(argv[1]) : 60;
  if (argc > 2) R.seed(strtoull(argv[2], nullptr, 10));
  screen::loadFonts();
  spr.setColorDepth(16);
  spr.createSprite(screen::W, screen::H);
  auto t0 = std::chrono::steady_clock::now();
  auto left = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < seconds; };
  uint64_t rounds = 0, screens = 0;
  double tm[6] = {};
  auto clock = [] { return std::chrono::steady_clock::now(); };
  auto secs = [](auto a, auto b) { return std::chrono::duration<double>(b - a).count(); };
  while (left()) {
    auto a = clock();
    for (int k = 0; k < 200; k++) fuzzDecoder();
    auto b = clock(); tm[0] += secs(a, b);
    for (int k = 0; k < 200; k++) { fuzzBackup(); fuzzVersion(); }
    auto c = clock(); tm[1] += secs(b, c);
    for (int k = 0; k < 20; k++) fuzzModel();
    auto d = clock(); tm[2] += secs(c, d);
    for (int k = 0; k < 20; k++) fuzzKey();
    auto e = clock(); tm[3] += secs(d, e);
    fuzzHistory();
    auto f = clock(); tm[4] += secs(e, f);
    fuzzScreen();
    tm[5] += secs(f, clock());
    screens++;
    rounds++;
  }
  if (getenv("FUZZ_TIMES"))
    printf("time: decoder %.1f s, backup %.1f, model %.1f, key %.1f, history %.1f, screens %.1f\n", tm[0], tm[1], tm[2], tm[3], tm[4], tm[5]);
  printf("fuzz: %llu rounds, %llu decodes, %llu screens with 8 touches each, %d actions: no faults\n",
         (unsigned long long)rounds, (unsigned long long)decodes, (unsigned long long)screens, calls);
  return 0;
}
