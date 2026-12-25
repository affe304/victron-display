// Draws the screen's pages on a PC with the firmware's own drawing code and writes PPM pictures.
// Example data are packed like the real Victron records and decoded with victron_ble.cpp.
//   sh test/render_screens.sh   (pictures in test/out/)
#include <stdio.h>
#include <string.h>
#include <vector>
#include <LovyanGFX.hpp>
#include "screen_draw.h"
#include "history.h"
#include "demo.h"
#include "frame_diff.h"
#include <chrono>

struct Pack {  // little endian bit fields, LSB first, like Victron's records
  uint8_t b[16] = {};
  void put(int start, int n, uint32_t v) { for (int i = 0; i < n; i++) if (v >> i & 1) b[(start + i) >> 3] |= 1 << ((start + i) & 7); }
};
static uint32_t s16(double v, double k) { return (uint16_t)(int16_t)lround(v / k); }

struct Holder { vble::Decoded dec; Pack p; scr::Dev d; std::string name; };
static std::vector<Holder*> all;
static scr::Dev& add(const char* name, uint8_t rt, const Pack& p, uint32_t age = 1500) {
  Holder* h = new Holder;
  h->p = p; h->name = name;
  bool psu = false;
  vble::decode(rt, h->p.b, 16, psu, h->dec);
  h->d.name = h->name.c_str(); h->d.rt = rt; h->d.age = age; h->d.heard = age;
  h->d.dec = &h->dec; h->d.plain = h->p.b; h->d.plainLen = 16;
  all.push_back(h);
  return h->d;
}
static Pack shunt(double v, double a, double soc) {
  Pack p; p.put(0, 16, 425); p.put(16, 16, s16(v, .01)); p.put(32, 16, 0); p.put(48, 16, s16(12.71, .01)); p.put(64, 2, 0);
  p.put(66, 22, (uint32_t)(int32_t)lround(a * 1000) & 0x3FFFFF); p.put(88, 20, 412); p.put(108, 10, (uint32_t)lround(soc * 10)); return p;
}
static Pack xs(int st, int err, double vo, double io, double vi, double ii, uint32_t off) {
  Pack p; p.put(0, 8, st); p.put(8, 8, err); p.put(16, 16, s16(vo, .01)); p.put(32, 16, s16(io, .1)); p.put(48, 16, (uint32_t)lround(vi * 100));
  p.put(64, 16, (uint32_t)lround(ii * 10)); p.put(80, 32, off); return p;
}
static Pack mppt(int st, int err, double v, double a, double kwh, double w) {
  Pack p; p.put(0, 8, st); p.put(8, 8, err); p.put(16, 16, s16(v, .01)); p.put(32, 16, s16(a, .1));
  p.put(48, 16, (uint32_t)lround(kwh * 100)); p.put(64, 16, (uint32_t)lround(w)); p.put(80, 9, 0x1FF); return p;
}
static Pack tr(int st, int err, double vi, double vo, uint32_t off) {
  Pack p; p.put(0, 8, st); p.put(8, 8, err); p.put(16, 16, (uint32_t)lround(vi * 100)); p.put(32, 16, s16(vo, .01)); p.put(48, 32, off); return p;
}
// alarms: 9 two-bit fields from bit 72, 1 ok, 2 warning, 3 alarm. io: ATC (58), ATD (60)
static Pack acc(int st, double v, double a, double acA, double v2 = -1) {  // a shore power charger, AC charger record
  Pack p; p.put(0, 8, st); p.put(8, 8, 0); p.put(16, 13, (uint32_t)lround(v * 100)); p.put(29, 11, (uint32_t)lround(a * 10));
  p.put(40, 13, v2 < 0 ? 0x1FFF : (uint32_t)lround(v2 * 100)); p.put(53, 11, v2 < 0 ? 0x7FF : 0);
  p.put(64, 13, 0x1FFF); p.put(77, 11, 0x7FF); p.put(88, 7, 31 + 40); p.put(95, 9, (uint32_t)lround(acA * 10)); return p;
}
static Pack bms(int err, double v, double a, double soc, double t, int warnK = -1, int lvl = 1, int atc = 1, int atd = 1) {
  Pack p; p.put(0, 8, err); p.put(8, 16, 0xFFFF); p.put(24, 16, s16(v, .01)); p.put(40, 16, s16(a, .1));
  p.put(56, 2, 1); p.put(58, 2, atc); p.put(60, 2, atd); p.put(62, 2, 2);
  for (int k = 0; k < 9; k++) p.put(72 + 2 * k, 2, k == warnK ? lvl : 1);
  p.put(90, 10, (uint32_t)lround(soc * 10)); p.put(100, 20, 120); p.put(120, 7, (uint32_t)lround(t + 40)); return p;
}

// The history: memory as "flash", filled with 30 days that look like a boat: the fridge and the
// lights at night, the engine some mornings
#include <cmath>
struct Mem : hist::Flash {
  std::vector<uint8_t> b = std::vector<uint8_t>(864 * 4096, 0xFF);
  int32_t h = -1;
  uint32_t size() override { return b.size(); }
  bool read(uint32_t o, void* p, size_t n) override { memcpy(p, &b[o], n); return true; }
  bool write(uint32_t o, const void* p, size_t n) override { for (size_t i = 0; i < n; i++) b[o + i] &= ((const uint8_t*)p)[i]; return true; }
  bool erase(uint32_t o) override { memset(&b[o / 4096 * 4096], 0xFF, 4096); return true; }
  int32_t loadHead() override { return h; }
  void saveHead(int32_t s) override { h = s; }
};
static Mem histMem;
static uint32_t fillHistory() {
  hist::begin(&histMem);
  uint32_t t0 = 1764500000, ms = 0;
  double soc = 92;
  for (int day = 0; day < 30; day++) {
    bool engine = day % 2 == 1;
    for (int s = 0; s < 86400; s += 10) {
      int hour = s / 3600;
      double load = (hour >= 18 && hour < 23 ? -9 : -2.5) + 1.2 * sin(s / 900.0);
      double eng = engine && hour >= 9 && hour < 12 ? 62 : 0;
      // the sun from 6 to 20, a cloudy day now and then, passing clouds
      double sunUp = (s - 6 * 3600) / (14.0 * 3600);
      double pv = sunUp > 0 && sunUp < 1 ? (day % 5 == 3 ? 120 : 380) * pow(sin(M_PI * sunUp), 1.5) : 0;
      if (pv > 0 && (s / 600) % 7 == 2) pv *= 0.45;
      if (s % 7200 < 30) load -= 55;  // a short heavy load now and then (the windlass, a kettle)
      double a = load + eng + pv / 13.2;
      soc += a * 10 / 3600 / 400 * 100;  // 400 Ah bank
      if (soc > 100) soc = 100, a = load < 0 ? 0 : a;
      if (soc < 5) soc = 5;
      double v = 12.4 + soc / 100 * 0.9 + a * 0.004;
      for (int k = 0; k < 10; k++)
        hist::feed(ms + k * 1000, t0 + day * 86400 + s + k, soc, v, a, eng, eng > 0 ? 14.1 : 12.7, pv);
      ms += 10000;
    }
  }
  return t0 + 30 * 86400;
}

static void save(LGFX_Sprite& s, const char* file) {
  std::vector<uint8_t> rgb(screen::W * screen::H * 3);
  s.readRectRGB(0, 0, screen::W, screen::H, rgb.data());
  FILE* f = fopen(file, "wb");
  fprintf(f, "P6\n%d %d\n255\n", screen::W, screen::H);
  fwrite(rgb.data(), 1, rgb.size(), f);
  fclose(f);
  printf("%s\n", file);
}

static void page(LGFX_Sprite& s, screen::Ui& ui, std::vector<scr::Dev>& v, const screen::Info& in, const char* file,
                 uint32_t ms = 800) {  // 800 ms: the pulse at its brightest
  screen::draw(s, ui, v.data(), v.size(), in, ms);
  save(s, file);
}

int main() {
  screen::loadFonts();
  LGFX_Sprite s;
  s.setColorDepth(16);
  s.createSprite(screen::W, screen::H);
  screen::Info in;
  in.fw = "1.0.0"; in.apOn = true; in.apSsid = "Spruce Hill Victron Bridge"; in.apPass = "victron123"; in.host = "sprucehill";
  in.wifiMode = 1; in.wifiMinutes = 27; in.n2kOn = true; in.n2kHeard = true; in.n2kSent = 18342; in.voiceOk = true;
  static screen::Near near[3];
  near[0].mac = 0xC03B98112233ULL; near[0].rt = 0x0A; near[0].rssi = -58; near[0].readout = true;
  snprintf(near[0].name, sizeof(near[0].name), "SuperPack NG HQ2345ABCDE");
  near[1].mac = 0xD45A11223344ULL; near[1].rt = 0x02; near[1].rssi = -71; near[1].readout = true;
  near[2].mac = 0xE1E2E3E4E5E6ULL; near[2].rt = 0; near[2].rssi = -80; near[2].readout = false;
  in.near = near; in.nearN = 3;

  add("SmartShunt", 0x02, shunt(13.31, -12.4, 78.4));
  add("Orion XS 1", 0x0F, xs(3, 0, 14.12, 21.3, 13.94, 22.6, 0));
  add("Orion XS 2", 0x0F, xs(3, 0, 14.10, 20.8, 13.92, 22.1, 0));
  add("Orion-Tr 18 A", 0x04, tr(5, 0, 13.88, 13.52, 0));
  add("Battery 1", 0x0A, bms(0, 13.31, -3.1, 79, 18));
  add("Battery 2", 0x0A, bms(44, 13.30, 0, 0, 17));
  add("Battery 3", 0x0A, bms(0, 13.29, -3.0, 77, 19, 6, 2));
  scr::Dev& b4 = add("Battery 4", 0x0A, bms(0, 13.31, -3.2, 78, 18));
  b4.age = 7 * 60 * 1000; b4.heard = b4.age; b4.rssi = -91;
  std::vector<scr::Dev> v; for (auto* h : all) v.push_back(h->d);

  screen::Ui ui;
  ui.page = screen::P_HOME; page(s, ui, v, in, "test/out/01-overview.ppm");
  page(s, ui, v, in, "test/out/01b-overview-pulse-low.ppm", 0);
  {  // the battery resting, then charging
    scr::Dev keep = v[0];
    add("SmartShunt", 0x02, shunt(13.02, -0.4, 78.4)); v[0] = all.back()->d; page(s, ui, v, in, "test/out/01d-overview-idle.ppm");
    add("SmartShunt", 0x02, shunt(13.92, 29.6, 78.4)); v[0] = all.back()->d; page(s, ui, v, in, "test/out/01e-overview-charging.ppm");
    {  // the SmartShunt's aux input measures something else (here: nothing): no starter battery line
      Pack p = shunt(13.92, 29.6, 78.4); p.b[8] |= 3;  // aux mode 3, bits 64-65
      add("SmartShunt", 0x02, p); v[0] = all.back()->d; page(s, ui, v, in, "test/out/01h-overview-no-starter.ppm");
    }
    add("SmartShunt", 0x02, shunt(12.48, -8.2, 17.6)); v[0] = all.back()->d;
    screen::Info al = in; al.socAlarm = true; page(s, ui, v, al, "test/out/01f-overview-alarm.ppm");
    al.socAlarmAcked = true; page(s, ui, v, al, "test/out/01g-overview-alarm-silenced.ppm");
    { screen::Info st = in; st.startAlarm = true; page(s, ui, v, st, "test/out/01i-overview-starter-alarm.ppm");
      scr::lang = scr::LANG_SV; page(s, ui, v, st, "test/out/01j-overview-starter-alarm-sv.ppm");
      st.startAlarmAcked = true; page(s, ui, v, st, "test/out/01k-overview-starter-silenced-sv.ppm"); scr::lang = scr::LANG_EN; }
    v[0] = keep; ui = screen::Ui(); ui.page = screen::P_HOME;
    page(s, ui, v, in, "test/out/01-overview.ppm");  // back to discharging
  }
  scr::lang = scr::LANG_SV; page(s, ui, v, in, "test/out/01c-overview-sv.ppm"); scr::lang = scr::LANG_EN;
  ui.page = screen::P_MENU; ui.view = screen::V_LIST; page(s, ui, v, in, "test/out/02-devices.ppm");
  ui.scroll = 4; page(s, ui, v, in, "test/out/03-devices-more.ppm"); ui.scroll = 0;
  ui.view = screen::V_DEVICE; ui.sel = 5; page(s, ui, v, in, "test/out/04-device.ppm");
  ui.sel = 0; page(s, ui, v, in, "test/out/04b-device-shunt.ppm");
  scr::lang = scr::LANG_SV; page(s, ui, v, in, "test/out/04c-device-shunt-sv.ppm");
  scr::lang = scr::LANG_FI; ui.startTenths = 0; page(s, ui, v, in, "test/out/04d-device-shunt-fi-off.ppm");
  scr::lang = scr::LANG_EN; ui.startTenths = 120; ui.sel = 5;
  {  // Replace: a new unit for a broken one, among those heard of the same kind, then its key
    static int got = -1; static uint64_t gotMac = 0;
    screen::Actions ra;
    ra.replaceDevice = [](int i, uint64_t mac, const uint8_t*) -> const char* { got = i; gotMac = mac; return nullptr; };
    screen::Ui r; r.page = screen::P_MENU; r.view = screen::V_DEVICE; r.sel = 5;
    page(s, r, v, in, "test/out/04e-device-replace.ppm");
    int rx, ry, rw, rh, x = 300;
    for (; x > 100 && !(screen::hit(x, 26, rx, ry, rw, rh) && rx > 150 && rx < 330); x -= 4) {}
    screen::press(r, rx + rw / 2, 26, v.data(), v.size(), in, ra);
    if (r.view != screen::V_NEAR || r.swap != 5) { printf("FAIL: Replace did not open the list\n"); return 1; }
    page(s, r, v, in, "test/out/08-replace-choose.ppm");
    scr::lang = scr::LANG_SV; page(s, r, v, in, "test/out/08b-replace-choose-sv.ppm"); scr::lang = scr::LANG_EN;
    screen::press(r, 200, 76 + 22, v.data(), v.size(), in, ra);  // the SuperPack heard
    if (r.view != screen::V_KEY || r.mac != near[0].mac) { printf("FAIL: choosing the new unit\n"); return 1; }
    snprintf(r.key, sizeof(r.key), "00112233445566778899aabbccddeeff");
    page(s, r, v, in, "test/out/08c-replace-key.ppm");
    screen::press(r, 445, 130 + 2 * 46 + 20, v.data(), v.size(), in, ra);  // OK
    if (got != 5 || gotMac != near[0].mac || r.view != screen::V_DEVICE || r.sel != 5 || r.swap != -1) {
      printf("FAIL: the new unit was not put in place (%d)\n", got); return 1; }
    page(s, r, v, in, "test/out/08d-replaced.ppm");
    // an Orion XS: no new one of its kind heard; Back goes to its page
    r = screen::Ui(); r.page = screen::P_MENU; r.view = screen::V_NEAR; r.swap = 1; r.sel = 1;
    scr::lang = scr::LANG_SV; page(s, r, v, in, "test/out/08e-replace-none-sv.ppm"); scr::lang = scr::LANG_EN;
    screen::press(r, 30, 26, v.data(), v.size(), in, ra);
    if (r.view != screen::V_DEVICE || r.sel != 1 || r.swap != -1) { printf("FAIL: Back from Replace\n"); return 1; }
  }
  ui.view = screen::V_SETTINGS; page(s, ui, v, in, "test/out/05-settings.ppm");
  ui.view = screen::V_NEAR; page(s, ui, v, in, "test/out/06-add.ppm");
  ui.view = screen::V_KEY; ui.mac = 0xC03B98112233ULL; snprintf(ui.who, sizeof(ui.who), "SuperPack NG HQ2345"); snprintf(ui.key, sizeof(ui.key), "0a1b2c3d4e5f60718293");
  page(s, ui, v, in, "test/out/07-key.ppm");
  {  // the WiFi menu: connected at a marina, a newer version on GitHub; the networks; the password
    static screen::WifiNet nets[6];
    const char* names[6] = {"Marina Guest", "Hemma 5G", "VAGA", "Telia-2G-8F21", "Free WiFi", "Långedrag Hamn"};
    int8_t rs[6] = {-52, -61, -66, -71, -78, -84};
    for (int i = 0; i < 6; i++) { snprintf(nets[i].ssid, sizeof(nets[i].ssid), "%s", names[i]); nets[i].rssi = rs[i]; nets[i].open = i == 4; }
    screen::Info w = in;
    w.staWanted = true; w.staOk = true; w.staSsid = "Marina Guest"; snprintf(w.ip, sizeof(w.ip), "10.20.31.44");
    w.nets = nets; w.netsN = 6; w.inet = 1; w.latest = "1.0.2"; w.newer = true; w.updAgeS = 40;
    ui.view = screen::V_WIFI; page(s, ui, v, w, "test/out/20-wifi.ppm");
    { screen::Info u = w; u.latest = "1.0.0"; u.newer = false; u.updAgeS = 3 * 3600 + 600;  // an answer from hours ago
      page(s, ui, v, u, "test/out/20b-wifi-checked-hours-ago.ppm");
      scr::lang = scr::LANG_SV; u.updAgeS = 240; page(s, ui, v, u, "test/out/20c-wifi-up-to-date-sv.ppm");
      scr::lang = scr::LANG_FI; u.latest = "1.0.2"; u.newer = true; page(s, ui, v, u, "test/out/20d-wifi-newer-fi.ppm");
      // WiFi off with a network chosen: it says Off first, not the network's name as if connected
      scr::lang = scr::LANG_SV; u = w; u.staOk = false; u.wifiMode = 0; u.apOn = false; u.ip[0] = 0; u.latest = "1.6.1"; u.newer = false;
      u.updAgeS = 2 * 86400; page(s, ui, v, u, "test/out/20e-wifi-off-sv.ppm");
      u.wifiMode = 1; u.wifiMinutes = 29; u.apOn = true; page(s, ui, v, u, "test/out/20f-wifi-connecting-sv.ppm");
      scr::lang = scr::LANG_EN; u.wifiMode = 0; u.apOn = false; page(s, ui, v, u, "test/out/20g-wifi-off.ppm");
      scr::lang = scr::LANG_EN; }
    // the backup page, and the offer on a new display with the old one's card
    { screen::Info b = in; b.unixNow = 1798024000; b.realDevices = (int)v.size();
      ui.view = screen::V_BACKUP;
      b.sd = 0; page(s, ui, v, b, "test/out/25-backup-no-card.ppm");
      b.sd = 2; b.sdDevices = 8; b.sdSaved = b.unixNow - 240; b.sdSame = true; page(s, ui, v, b, "test/out/25b-backup-saved.ppm");
      b.sdSame = false; b.sdForeign = true; b.sdSaved = b.unixNow - 3 * 86400; ui.confirm = 1;
      page(s, ui, v, b, "test/out/25c-backup-other-display-restore-ask.ppm");
      ui.confirm = 2; page(s, ui, v, b, "test/out/25l-replace-ask.ppm"); ui.confirm = 0;
      {  // Change display: the backup page's button, the question, a save, then the steps
        static int saves = 0;
        screen::Actions ha;
        ha.backupSave = []() -> const char* { saves++; return nullptr; };
        screen::Info c = b; c.sdForeign = false; c.sdSame = true;
        screen::Ui h; h.page = screen::P_MENU; h.view = screen::V_BACKUP;
        page(s, h, v, c, "test/out/27-backup-change-display.ppm");
        int rx, ry, rw, rh, x = 470;
        for (; x > 0 && !(screen::hit(x, 146, rx, ry, rw, rh) && x > 280); x -= 6) {}
        screen::press(h, x, 146, v.data(), v.size(), c, ha);
        if (h.confirm != 4 || saves) { printf("FAIL: Change display did not ask first\n"); return 1; }
        scr::lang = scr::LANG_SV; page(s, h, v, c, "test/out/27b-change-display-ask-sv.ppm"); scr::lang = scr::LANG_EN;
        page(s, h, v, c, "test/out/27c-change-display-ask.ppm");
        screen::press(h, 330, 200, v.data(), v.size(), c, ha);  // Save the backup
        if (h.confirm != 5 || saves != 1) { printf("FAIL: Change display did not save and show the steps\n"); return 1; }
        scr::lang = scr::LANG_SV; page(s, h, v, c, "test/out/27d-change-display-steps-sv.ppm"); scr::lang = scr::LANG_EN;
        page(s, h, v, c, "test/out/27e-change-display-steps.ppm");
        screen::press(h, 240, 200, v.data(), v.size(), c, ha);  // OK
        if (h.confirm) { printf("FAIL: OK did not close the steps\n"); return 1; }
        c.sd = 0; h.confirm = 4; scr::lang = scr::LANG_SV; page(s, h, v, c, "test/out/27f-change-display-no-card-sv.ppm");
        scr::lang = scr::LANG_EN;
      }
      scr::lang = scr::LANG_SV; ui.theme = screen::T_NIGHT; page(s, ui, v, b, "test/out/25d-backup-other-sv-night.ppm"); ui.theme = screen::T_DAY;
      // factory reset, pressed once: it says what goes and what stays
      ui.confirm = 3; page(s, ui, v, b, "test/out/26b-factory-reset-ask-sv.ppm");
      scr::lang = scr::LANG_FI; page(s, ui, v, b, "test/out/26c-factory-reset-ask-fi.ppm");
      scr::lang = scr::LANG_EN; ui.confirm = 0; b.sdSame = true; b.sdForeign = false;
      page(s, ui, v, b, "test/out/26-backup-with-reset.ppm"); ui.confirm = 3;
      page(s, ui, v, b, "test/out/26a-factory-reset-ask.ppm"); ui.confirm = 0;
      scr::lang = scr::LANG_SV;
      std::vector<scr::Dev> none;
      b.realDevices = 0; ui.view = screen::V_LIST;
      page(s, ui, none, b, "test/out/25e-restore-offer-sv.ppm");
      scr::lang = scr::LANG_FI; page(s, ui, none, b, "test/out/25f-restore-offer-fi.ppm");
      scr::lang = scr::LANG_EN; page(s, ui, none, b, "test/out/25g-restore-offer.ppm");
      {  // Restore asks first, in a box: Cancel does nothing, Yes restores; the first tap's place is no button then
        static int restores = 0;
        screen::Actions ra;
        ra.backupRestore = []() -> const char* { restores++; return nullptr; };
        screen::press(ui, 80, 138, none.data(), 0, b, ra);  // Restore, on the new display's list
        if (ui.confirm != 1 || restores) { printf("FAIL: Restore did not ask first\n"); return 1; }
        scr::lang = scr::LANG_SV; page(s, ui, none, b, "test/out/25j-restore-ask-sv.ppm"); scr::lang = scr::LANG_EN;
        page(s, ui, none, b, "test/out/25k-restore-ask.ppm");
        screen::press(ui, 80, 138, none.data(), 0, b, ra);  // the same spot again: nothing
        if (ui.confirm != 1 || restores) { printf("FAIL: a second tap on the same spot restored\n"); return 1; }
        page(s, ui, none, b, "/tmp/ask.ppm");
        screen::press(ui, 130, 200, none.data(), 0, b, ra);  // Cancel
        if (ui.confirm || restores) { printf("FAIL: Cancel did not close the question\n"); return 1; }
        page(s, ui, none, b, "/tmp/ask.ppm");
        screen::press(ui, 80, 138, none.data(), 0, b, ra);
        page(s, ui, none, b, "/tmp/ask.ppm");
        screen::press(ui, 330, 200, none.data(), 0, b, ra);  // Yes
        if (ui.confirm || restores != 1) { printf("FAIL: Yes did not restore\n"); return 1; }
        ui.msg[0] = 0;
      }
      ui.view = screen::V_SETTINGS; scr::lang = scr::LANG_SV; page(s, ui, v, b, "test/out/25h-settings-sv.ppm");
      scr::lang = scr::LANG_FI; page(s, ui, v, b, "test/out/25i-settings-fi.ppm");
      scr::lang = scr::LANG_EN; ui.view = screen::V_LIST; }
    ui.view = screen::V_NETS; ui.scroll = 0; page(s, ui, v, w, "test/out/21-wifi-nets.ppm");
    ui.view = screen::V_PASS; snprintf(ui.ssid, sizeof(ui.ssid), "Hemma 5G"); snprintf(ui.pass, sizeof(ui.pass), "Segla2024"); ui.kb = 0;
    page(s, ui, v, w, "test/out/22-wifi-pass.ppm");
    ui.kb = 2; page(s, ui, v, w, "test/out/23-wifi-pass-123.ppm"); ui.kb = 0; ui.pass[0] = 0;
    w.staOk = false; w.staWanted = false; w.latest = ""; w.newer = false; w.wifiMode = 0; w.apOn = false;
    scr::lang = scr::LANG_SV; ui.view = screen::V_WIFI; page(s, ui, v, w, "test/out/24-wifi-sv-off.ppm"); scr::lang = scr::LANG_EN;
  }

  // the engine is off: both Orion XS off with "engine shutdown"; a SuperPack in alarm. In Swedish.
  scr::lang = scr::LANG_SV;
  add("Orion XS 1", 0x0F, xs(0, 0, 13.30, 0, 12.64, 0, 0x80));
  add("Orion XS 2", 0x0F, xs(0, 0, 13.30, 0, 12.63, 0, 0x80));
  add("Battery 1", 0x0A, bms(0, 12.71, -48.2, 11, 18, 0, 3, 1, 2));
  { size_t k = all.size(); v[1] = all[k - 3]->d; v[2] = all[k - 2]->d; v[4] = all[k - 1]->d; }
  in.wifiMode = 0;
  ui = screen::Ui();
  ui.page = screen::P_HOME; page(s, ui, v, in, "test/out/08-engine-off-sv.ppm");
  ui.page = screen::P_MENU; ui.view = screen::V_LIST; page(s, ui, v, in, "test/out/09-devices-sv.ppm");
  ui.scroll = 4; page(s, ui, v, in, "test/out/10-devices-more-sv.ppm"); ui.scroll = 0;
  ui.view = screen::V_SETTINGS; page(s, ui, v, in, "test/out/11-settings-sv.ppm");
  scr::lang = scr::LANG_EN;
  {  // the colours: the page to choose, and the overview in every theme
    static const char* const NM[screen::T_COUNT] = {"day", "night", "red", "ocean", "sand", "sun"};
    char f[64];
    for (int t = 0; t < screen::T_COUNT; t++) {
      ui = screen::Ui(); ui.theme = (uint8_t)t;
      ui.page = screen::P_HOME; snprintf(f, sizeof f, "test/out/14%c-theme-%s.ppm", 'a' + t, NM[t]); page(s, ui, v, in, f);
      ui.page = screen::P_MENU; ui.view = screen::V_THEME;
      snprintf(f, sizeof f, "test/out/15%c-colours-%s.ppm", 'a' + t, NM[t]); page(s, ui, v, in, f);
    }
    ui = screen::Ui(); ui.page = screen::P_MENU; ui.view = screen::V_SETTINGS; ui.theme = screen::T_RED;
    scr::lang = scr::LANG_SV; page(s, ui, v, in, "test/out/16-settings-red-sv.ppm");
    ui.view = screen::V_THEME; page(s, ui, v, in, "test/out/16b-colours-red-sv.ppm");
    ui.theme = screen::T_OCEAN; ui.view = screen::V_DEVICE; ui.sel = 0; page(s, ui, v, in, "test/out/16c-device-ocean-sv.ppm");
    ui.theme = screen::T_SUN; ui.page = screen::P_HIST; page(s, ui, v, in, "test/out/16d-history-sun-sv.ppm");
    scr::lang = scr::LANG_EN;
    // a tap on a theme chooses it, Back goes to the settings
    ui = screen::Ui(); ui.page = screen::P_MENU; ui.view = screen::V_THEME; page(s, ui, v, in, "/tmp/theme-tap.ppm");
    screen::Actions na;
    screen::press(ui, 10 + 2 * 156 + 70, 52 + 104 + 40, v.data(), v.size(), in, na);  // the sixth: sunlight
    if (ui.theme != screen::T_SUN || !ui.settingsChanged) { printf("FAIL: tapping a theme did not choose it\n"); return 1; }
    page(s, ui, v, in, "/tmp/theme-tap.ppm");
    screen::press(ui, 30, 26, v.data(), v.size(), in, na);
    if (ui.view != screen::V_SETTINGS) { printf("FAIL: Back from the colours did not go to the settings\n"); return 1; }
  }
  ui = screen::Ui(); ui.theme = screen::T_NIGHT;
  ui.page = screen::P_HOME; page(s, ui, v, in, "test/out/12-overview-night.ppm");
  ui.page = screen::P_MENU; ui.view = screen::V_LIST; ui.scroll = 4; page(s, ui, v, in, "test/out/13-devices-night.ppm");
  // Finnish
  scr::lang = scr::LANG_FI;
  ui = screen::Ui();
  ui.page = screen::P_HOME; page(s, ui, v, in, "test/out/14-overview-fi.ppm");
  ui.page = screen::P_MENU; ui.view = screen::V_LIST; page(s, ui, v, in, "test/out/15-devices-fi.ppm");
  ui.scroll = 4; page(s, ui, v, in, "test/out/16-devices-more-fi.ppm"); ui.scroll = 0;
  in.wifiMode = 1; ui.view = screen::V_SETTINGS; page(s, ui, v, in, "test/out/17-settings-fi.ppm");
  ui.view = screen::V_DEVICE; ui.sel = 5; page(s, ui, v, in, "test/out/18-device-fi.ppm");
  ui.view = screen::V_KEY; snprintf(ui.who, sizeof(ui.who), "SuperPack NG"); page(s, ui, v, in, "test/out/19-key-fi.ppm");
  // the history page
  {
    scr::lang = scr::LANG_EN;
    screen::Info h = in;
    h.unixNow = fillHistory();
    h.histCount = hist::count();
    ui = screen::Ui();
    ui.page = screen::P_HIST;
    const char* names[4] = {"soc", "v", "a", "engine"};
    char f[64];
    for (int q = 0; q < 4; q++) {
      ui.histQ = q; ui.histRange = 0;
      snprintf(f, sizeof(f), "test/out/30-history-%s-24h.ppm", names[q]); page(s, ui, v, h, f);
    }
    ui.histQ = 0; ui.histRange = 1; page(s, ui, v, h, "test/out/31-history-soc-7d.ppm");
    ui.histRange = 2; page(s, ui, v, h, "test/out/32-history-soc-30d.ppm");
    ui.histQ = 2; ui.histRange = 1; page(s, ui, v, h, "test/out/33-history-a-7d.ppm");
    scr::lang = scr::LANG_SV; ui.histQ = 0; ui.histRange = 1; page(s, ui, v, h, "test/out/34-history-soc-7d-sv.ppm");
    // with solar chargers: the solar page, its tab, and the solar graph
    {
      std::vector<scr::Dev> vs = v;
      vs.push_back(add("MPPT 100/30 Stern", vble::REC_SOLAR, mppt(3, 0, 13.42, 14.6, 1.24, 196)));
      vs.push_back(add("MPPT 75/15 Sprayhood", vble::REC_SOLAR, mppt(3, 0, 13.41, 8.3, 0.71, 112)));
      ui = screen::Ui(); scr::lang = scr::LANG_EN;
      ui.page = screen::P_SOLAR; page(s, ui, vs, h, "test/out/40-solar.ppm");
      ui.page = screen::P_HOME; page(s, ui, vs, h, "test/out/41-overview-with-solar.ppm");
      ui.page = screen::P_HIST; ui.histQ = hist::Q_PV; ui.histRange = 0; page(s, ui, vs, h, "test/out/42-history-solar-24h.ppm");
      ui.histRange = 1; page(s, ui, vs, h, "test/out/43-history-solar-7d.ppm");
      ui.histQ = hist::Q_A; ui.histRange = 0; page(s, ui, vs, h, "test/out/44-history-a-24h-solar.ppm");
      scr::lang = scr::LANG_SV; ui.page = screen::P_SOLAR; page(s, ui, vs, h, "test/out/45-solar-sv.ppm");
      ui.page = screen::P_HIST; ui.histQ = hist::Q_PV; ui.histRange = 2; page(s, ui, vs, h, "test/out/46-history-solar-30d-sv.ppm");
      scr::lang = scr::LANG_FI; ui.page = screen::P_SOLAR; ui.theme = screen::T_NIGHT; page(s, ui, vs, h, "test/out/47-solar-fi-night.ppm");
      ui.page = screen::P_HIST; ui.histQ = hist::Q_ENG; ui.histRange = 0; page(s, ui, vs, h, "test/out/48-history-fi-night.ppm");
      // a big figure: 1240 W, and a full battery (100 %)
      std::vector<scr::Dev> vb = v;
      vb[0] = add("SmartShunt", 0x02, shunt(13.62, 2.1, 100));
      vb.push_back(add("MPPT 250/60", vble::REC_SOLAR, mppt(4, 0, 14.32, 84.6, 4.31, 1240)));
      ui = screen::Ui(); scr::lang = scr::LANG_EN; ui.page = screen::P_SOLAR; page(s, ui, vb, h, "test/out/51-solar-big.ppm");
      ui.page = screen::P_HOME; page(s, ui, vb, h, "test/out/52-overview-full.ppm");
      // one charger, evening: off, nothing coming in
      std::vector<scr::Dev> v1 = v;
      v1.push_back(add("MPPT 100/30", vble::REC_SOLAR, mppt(0, 0, 12.81, 0, 1.92, 0)));
      ui = screen::Ui(); scr::lang = scr::LANG_EN; ui.page = screen::P_SOLAR; page(s, ui, v1, h, "test/out/49-solar-evening.ppm");
      // the solar charger removed while its page is open: back to the overview
      ui.page = screen::P_SOLAR; page(s, ui, v, h, "test/out/50-solar-removed.ppm");
      // shore power: with the engine's chargers and the sun (three small cards), with the engine only,
      // and without shore power (its Bluetooth off)
      // the figures fit together: 22,9 A from the sun and 24,6 A from the shore, 41,5 A into the battery:
      // the boat uses the 6,0 A left over
      std::vector<scr::Dev> va = vs;
      va[0] = add("SmartShunt", 0x02, shunt(14.21, 41.5, 78));
      va.push_back(add("Blue Smart IP22 12/30", vble::REC_AC_CHARGER, acc(4, 14.38, 24.6, 2.9, 14.31)));
      ui = screen::Ui(); scr::lang = scr::LANG_EN; ui.page = screen::P_HOME; page(s, ui, va, h, "test/out/53-overview-shore-3.ppm");
      scr::lang = scr::LANG_SV; page(s, ui, va, h, "test/out/53b-overview-shore-3-sv.ppm");
      ui.theme = screen::T_NIGHT; page(s, ui, va, h, "test/out/53c-overview-shore-3-night.ppm"); ui.theme = screen::T_DAY;
      std::vector<scr::Dev> v2 = v;
      v2.push_back(add("Blue Smart IP22 12/30", vble::REC_AC_CHARGER, acc(5, 13.52, 3.1, 0.6)));
      page(s, ui, v2, h, "test/out/54-overview-shore-2-sv.ppm");
      std::vector<scr::Dev> v3 = v;
      v3.push_back(add("Blue Smart IP22 12/30", vble::REC_AC_CHARGER, acc(5, 13.52, 3.1, 0.6), 9 * 60 * 1000));
      page(s, ui, v3, h, "test/out/55-overview-no-shore-sv.ppm");
      ui.page = screen::P_MENU; ui.view = screen::V_LIST; page(s, ui, v3, h, "test/out/56-devices-no-shore-sv.ppm");
      ui.view = screen::V_DEVICE; ui.sel = (int)va.size() - 1; page(s, ui, va, h, "test/out/57-shore-charger-sv.ppm");
      scr::lang = scr::LANG_EN; page(s, ui, va, h, "test/out/57b-shore-charger.ppm");
      scr::lang = scr::LANG_EN;
    }
    // the update's screen, frame by frame (made into a GIF afterwards): the WiFi, GitHub, the
    // download, done
    {
      LGFX_Sprite f(&s);
      f.setColorDepth(16); f.createSprite(screen::W, screen::H);
      char file[64], line[96];
      int k = 0;
      for (int lg = 0; lg < 2; lg++) {
        scr::lang = lg ? scr::LANG_SV : scr::LANG_EN;
        for (uint32_t ms = 0; ms < 5600; ms += 40, k++) {
          float p = -1;
          if (ms < 900) snprintf(line, sizeof(line), "%s", scr::tr("Connecting to the WiFi …"));
          else if (ms < 1800) snprintf(line, sizeof(line), "%s", scr::tr("Looking online …"));
          else if (ms < 4800) {
            p = (ms - 1800) / 3000.0f;
            snprintf(line, sizeof(line), scr::tr("Downloading %s · %d %%"), "1.0.14", (int)(p * 100));
          } else p = 1, snprintf(line, sizeof(line), "%s", scr::tr("Installed. Restarting …"));
          screen::updateScreen(f, lg == 1, scr::tr("Installing update"), line, scr::tr("Do not switch off."), p, ms);
          if (lg == 0 || ms % 400 == 0) {
            snprintf(file, sizeof(file), "/tmp/upd/%04d.ppm", k);
            save(f, file);
          }
        }
      }
      scr::lang = scr::LANG_EN;
      screen::updateScreen(f, false, scr::tr("Installing update"), "Downloading 1.0.14 · 42 %", scr::tr("Do not switch off."), 0.42f, 700);
      save(f, "test/out/90-update.ppm");
      screen::updateScreen(f, true, scr::tr("Installing update"), "Downloading 1.0.14 · 42 %", scr::tr("Do not switch off."), 0.42f, 700);
      save(f, "test/out/90b-update-night.ppm");
      screen::splash(f, scr::tr("Starting"), false, 0.15f);
      save(f, "test/out/91-start.ppm");
      scr::lang = scr::LANG_FI;
      screen::splash(f, scr::tr("Bluetooth on, listening for devices …"), false, 0.85f);
      save(f, "test/out/91b-start-fi.ppm");
      scr::lang = scr::LANG_SV;
      screen::splash(f, scr::tr("Bluetooth on, listening for devices …"), true, 0.85f);
      save(f, "test/out/91c-start-night-sv.ppm");
      scr::lang = scr::LANG_EN;
    }
    // a finger on a button, a tab, a row: how it looks while pressed (day and night)
    {
      screen::Info pi = in; pi.socAlarm = false;
      struct P { screen::Page page; screen::View view; int x, y; bool night; const char* f; } ps[] = {
          {screen::P_HOME, screen::V_LIST, 400, 294, false, "test/out/80-pressed-tab.ppm"},
          {screen::P_MENU, screen::V_LIST, 345, 26, false, "test/out/81-pressed-add.ppm"},
          {screen::P_MENU, screen::V_LIST, 200, 100, false, "test/out/82-pressed-row.ppm"},
          {screen::P_MENU, screen::V_SETTINGS, 300, 160, false, "test/out/83-pressed-soft.ppm"},
          {screen::P_HOME, screen::V_LIST, 258, 140, false, "test/out/84-pressed-soc.ppm"},
          {screen::P_MENU, screen::V_SETTINGS, 300, 160, true, "test/out/85-pressed-soft-night.ppm"},
          {screen::P_MENU, screen::V_LIST, 345, 26, true, "test/out/86-pressed-add-night.ppm"},
          {screen::P_HOME, screen::V_LIST, 240, 294, true, "test/out/87-pressed-tab-night.ppm"},
      };
      for (auto& q : ps) {
        ui = screen::Ui(); scr::lang = scr::LANG_EN;
        ui.page = q.page; ui.view = q.view; ui.theme = q.night ? screen::T_NIGHT : screen::T_DAY;
        LGFX_Sprite f(&s);
        f.setColorDepth(16); f.createSprite(screen::W, screen::H);
        screen::draw(f, ui, v.data(), v.size(), pi, 1000);
        int rx, ry, rw, rh;
        if (screen::hit(q.x, q.y, rx, ry, rw, rh)) screen::pressedLook((uint16_t*)f.getBuffer(), screen::W, screen::H, rx, ry, rw, rh);
        else printf("  (nothing at %d,%d for %s)\n", q.x, q.y, q.f);
        save(f, q.f);
      }
    }
    // the demo mode: made-up devices at three moments of its round, and its history
    {
      screen::Info dm = in;
      dm.demo = true; dm.unixNow = 1766415600;  // 22 Dec 2025, 16:00 Swedish time
      dm.socAlarm = false;
      static scr::Dev dv[10];
      auto at = [&](uint32_t ms) { int k = demo::devices(ms, dv, 10); return std::vector<scr::Dev>(dv, dv + k); };
      ui = screen::Ui(); scr::lang = scr::LANG_EN;
      std::vector<scr::Dev> d1 = at(40000);
      ui.page = screen::P_HOME; page(s, ui, d1, dm, "test/out/60-demo-anchor.ppm");
      std::vector<scr::Dev> d2 = at(130000);
      page(s, ui, d2, dm, "test/out/61-demo-engine.ppm");
      std::vector<scr::Dev> d3 = at(200000);
      page(s, ui, d3, dm, "test/out/62-demo-sun.ppm");
      ui.page = screen::P_SOLAR; page(s, ui, d3, dm, "test/out/63-demo-solar.ppm");
      ui.page = screen::P_MENU; ui.view = screen::V_LIST; page(s, ui, d3, dm, "test/out/64-demo-devices.ppm");
      ui.scroll = 4; page(s, ui, d3, dm, "test/out/65-demo-devices-more.ppm"); ui.scroll = 0;
      ui.view = screen::V_DEVICE; ui.sel = 6; page(s, ui, d3, dm, "test/out/66-demo-battery3.ppm");
      ui.view = screen::V_SETTINGS; page(s, ui, d3, dm, "test/out/67-demo-settings.ppm");
      screen::Info off = dm; off.demo = false;
      page(s, ui, v, off, "test/out/68-settings-demo-off.ppm");
      // how much of the picture changes from one second to the next (what the panel is sent)
      {
        LGFX_Sprite a(&s), b(&s);
        a.setColorDepth(16), b.setColorDepth(16);
        a.createSprite(screen::W, screen::H), b.createSprite(screen::W, screen::H);
        screen::Ui u2; u2.page = screen::P_HOME;
        const char* pn[] = {"overview", "solar", "devices"};
        screen::Page pg[] = {screen::P_HOME, screen::P_SOLAR, screen::P_MENU};
        for (int p = 0; p < 3; p++) {
          u2.page = pg[p]; u2.view = screen::V_LIST;
          double sum = 0; int nn = 0;
          for (uint32_t t = 30000; t < 270000; t += 1000) {
            std::vector<scr::Dev> x = at(t);  // the demo's values live in one place: draw before the next
            screen::draw(a, u2, x.data(), x.size(), dm, t);
            std::vector<scr::Dev> y = at(t + 1000);
            screen::draw(b, u2, y.data(), y.size(), dm, t + 1000);
            uint32_t px = framediff::changes((uint16_t*)b.getBuffer(), (uint16_t*)a.getBuffer(), screen::W, screen::H,
                                             [](int, int, int, int) {});
            sum += px * 100.0 / (screen::W * screen::H), nn++;
          }
          printf("  (%s: %.1f %% sent per second on average)\n", pn[p], sum / nn);
          // the same way as screen.cpp: a "panel" that gets only the changed parts, through its
          // clip rectangle, must end up equal to the new picture
          LGFX_Sprite panel(&s);
          panel.setColorDepth(16), panel.createSprite(screen::W, screen::H);
          std::vector<uint16_t> shown(screen::W * screen::H);
          std::vector<scr::Dev> x = at(60000);
          screen::draw(a, u2, x.data(), x.size(), dm, 60000);
          a.pushSprite(&panel, 0, 0);
          memcpy(shown.data(), a.getBuffer(), shown.size() * 2);
          bool same = true;
          for (uint32_t t = 61000; t < 250000; t += 7000) {
            std::vector<scr::Dev> y = at(t);
            screen::draw(a, u2, y.data(), y.size(), dm, t);
            uint16_t* f = (uint16_t*)a.getBuffer();
            framediff::changes(f, shown.data(), screen::W, screen::H, [&](int cx, int cy, int cw, int ch) {
              panel.setClipRect(cx, cy, cw, ch);
              a.pushSprite(&panel, 0, 0);
              memcpy(shown.data() + cy * screen::W, f + cy * screen::W, ch * screen::W * 2);
            });
            panel.clearClipRect();
            same &= !memcmp(panel.getBuffer(), f, shown.size() * 2);
          }
          printf("  (%s: the panel %s the picture after sending only the changes)\n", pn[p], same ? "equals" : "DIFFERS FROM");
        }
      }
      // the running dots, drawn alone between pages, give the same picture as the whole page at that time
      {
        LGFX_Sprite a(&s), b(&s);
        a.setColorDepth(16), b.setColorDepth(16);
        a.createSprite(screen::W, screen::H), b.createSprite(screen::W, screen::H);
        screen::Ui u2; u2.page = screen::P_HOME;
        bool same = true;
        int moving = 0;
        for (uint32_t t = 30000; t < 250000; t += 7000) {
          std::vector<scr::Dev> x = at(t);
          screen::draw(b, u2, x.data(), x.size(), dm, t);
          if (!screen::pulsing()) continue;
          moving++;
          for (uint32_t k = 1; k <= 5; k++) {
            int r[2][4];
            screen::drawPulse(b, t + k * 137, r);
            screen::draw(a, u2, x.data(), x.size(), dm, t + k * 137);
            same &= !memcmp(a.getBuffer(), b.getBuffer(), screen::W * screen::H * 2);
          }
        }
        printf("  (running dots: %d moments with flow, the dots alone %s the whole page)\n", moving,
               same ? "equal" : "DIFFER FROM");
      }
      ui.page = screen::P_HOME; ui.view = screen::V_LIST;
      std::vector<scr::Dev> d4 = at(120000);
      // a tap on a card on the overview: its devices, or its one device
      {
        screen::Ui u3; u3.page = screen::P_HOME;
        screen::Actions na;
        struct { int x, y; const char* f; } taps[] = {{70, 60, "test/out/68a-tap-engine.ppm"}, {258, 140, "test/out/68b-tap-battery.ppm"},
                                                      {70, 200, "test/out/68c-tap-solar.ppm"}, {418, 130, "test/out/68d-tap-loads.ppm"}};
        for (auto& t : taps) {
          u3 = screen::Ui(); u3.page = screen::P_HOME;
          screen::draw(s, u3, d4.data(), d4.size(), dm, 120000);
          bool hit = screen::press(u3, t.x, t.y, d4.data(), d4.size(), dm, na);
          screen::draw(s, u3, d4.data(), d4.size(), dm, 120000);
          save(s, t.f);
          printf("  (tap %d,%d: %s, %s)\n", t.x, t.y, hit ? "opens" : "nothing", u3.view == screen::V_DEVICE ? "one device" : "a list");
        }
        // back from the list: the overview again
        u3 = screen::Ui(); u3.page = screen::P_HOME;
        screen::draw(s, u3, d4.data(), d4.size(), dm, 120000);
        screen::press(u3, 70, 60, d4.data(), d4.size(), dm, na);
        screen::draw(s, u3, d4.data(), d4.size(), dm, 120000);
        screen::press(u3, 30, 26, d4.data(), d4.size(), dm, na);
        printf("  (back from the engine's list: %s)\n", u3.page == screen::P_HOME ? "the overview" : "NOT the overview");
      }
      ui.theme = screen::T_NIGHT; page(s, ui, d4, dm, "test/out/69a-demo-engine-night.ppm");
      ui.page = screen::P_SOLAR; page(s, ui, d4, dm, "test/out/69b-demo-solar-night.ppm");
      ui.page = screen::P_MENU; ui.view = screen::V_SETTINGS; page(s, ui, d4, dm, "test/out/69c-demo-settings-night.ppm");
      ui.theme = screen::T_DAY; ui.page = screen::P_HOME; ui.view = screen::V_LIST;
      scr::lang = scr::LANG_FI; page(s, ui, d4, dm, "test/out/69d-demo-engine-fi.ppm");
      ui.page = screen::P_HIST; page(s, ui, d4, dm, "test/out/69e-demo-history-fi.ppm");
      ui.page = screen::P_MENU; ui.view = screen::V_DEVICE; ui.sel = 1; page(s, ui, d4, dm, "test/out/69f-demo-xs-fi.ppm");
      scr::lang = scr::LANG_SV; ui.page = screen::P_HOME; ui.view = screen::V_LIST; page(s, ui, d4, dm, "test/out/69g-demo-engine-sv.ppm");
      ui.page = screen::P_MENU; ui.view = screen::V_DEVICE; ui.sel = 8; page(s, ui, d4, dm, "test/out/69h-demo-mppt-sv.ppm");
      ui.sel = 3; page(s, ui, d4, dm, "test/out/69i-demo-orion-tr-sv.ppm");
      scr::lang = scr::LANG_FI; page(s, ui, d4, dm, "test/out/69j-demo-orion-tr-fi.ppm");
      scr::lang = scr::LANG_EN; page(s, ui, d4, dm, "test/out/69k-demo-orion-tr.ppm");
      { std::vector<scr::Dev> d5 = d4; d5[3].charges = scr::CH_SERVICE;  // the Orion-Tr charging the service battery
        page(s, ui, d5, dm, "test/out/69l-orion-tr-service.ppm");
        scr::lang = scr::LANG_SV; page(s, ui, d5, dm, "test/out/69m-orion-tr-service-sv.ppm");
        ui.sel = 1; page(s, ui, d5, dm, "test/out/69o-xs-charges-sv.ppm"); ui.sel = 3;
        ui.page = screen::P_HOME; ui.view = screen::V_LIST; page(s, ui, d5, dm, "test/out/69p-overview-3-units-sv.ppm");
        ui.page = screen::P_MENU; ui.view = screen::V_DEVICE;
        scr::lang = scr::LANG_EN; }
      ui.page = screen::P_HIST; ui.view = screen::V_LIST;
      const char* qn[5] = {"soc", "v", "a", "engine", "solar"};
      char f[64];
      for (int q = 0; q < 5; q++) {
        ui.histQ = q; ui.histRange = 0;
        auto t0 = std::chrono::steady_clock::now();
        snprintf(f, sizeof(f), "test/out/7%d-demo-history-%s-24h.ppm", q, qn[q]); page(s, ui, d3, dm, f);
        if (q == 0) printf("  (24 h: %.1f ms)\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
      }
      ui.histQ = 0; ui.histRange = 1; page(s, ui, d3, dm, "test/out/75-demo-history-soc-7d.ppm");
      auto t0 = std::chrono::steady_clock::now();
      ui.histRange = 2; page(s, ui, d3, dm, "test/out/76-demo-history-soc-30d.ppm");
      printf("  (30 d: %.1f ms)\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
      ui.histQ = 2; ui.histRange = 1; page(s, ui, d3, dm, "test/out/77-demo-history-a-7d.ppm");
      dm.unixNow = 0; ui.histQ = 4; ui.histRange = 0; page(s, ui, d3, dm, "test/out/78-demo-history-solar-noclock.ppm");
    }
    screen::Info e = in; ui.histQ = 0; ui.histRange = 0;
    Mem empty; hist::begin(&empty); e.histCount = 0; page(s, ui, v, e, "test/out/35-history-empty-sv.ppm");
    scr::lang = scr::LANG_EN;
  }
  {  // products no other picture has: a Phoenix inverter, a Smart Lithium battery and a DC meter (the
     // SmartShunt as a meter), with the payloads of test/test_decode.py; where they land, and their pages
    auto raw = [](const char* hex) { Pack p; for (int i = 0; i < 16 && hex[2 * i]; i++) { unsigned b; sscanf(hex + 2 * i, "%2x", &b); p.b[i] = (uint8_t)b; } return p; };
    Pack inv; inv.put(0, 8, 9); inv.put(8, 16, 0x100); inv.put(24, 16, 1290); inv.put(40, 16, 350); inv.put(56, 15, 23012); inv.put(71, 11, 15);
    std::vector<scr::Dev> o;
    o.push_back(add("SmartShunt", 0x02, shunt(13.10, -21.5, 64.0)));
    o.push_back(add("Phoenix 12/800", 0x03, inv));
    o.push_back(add("Smart Lithium 200Ah", 0x05, raw("00000006000047a3d1682c1a8d500acd")));
    o.push_back(add("Fridge meter", 0x0D, raw("fdffe40400008888020000ae28af8a5c")));
    screen::Ui u; u.page = screen::P_HOME; page(s, u, o, in, "test/out/58-overview-other-products.ppm");
    u.page = screen::P_MENU; u.view = screen::V_LIST; page(s, u, o, in, "test/out/58b-list-other-products.ppm");
    u.view = screen::V_DEVICE;
    u.sel = 1; page(s, u, o, in, "test/out/58c-inverter-overload.ppm");
    { Pack ok = inv; for (int b = 8; b < 24; b++) ok.b[b >> 3] &= ~(1 << (b & 7));  // no alarm
      o[1] = add("Phoenix 12/800", 0x03, ok); page(s, u, o, in, "test/out/58h-inverter.ppm"); }
    u.sel = 2; page(s, u, o, in, "test/out/58d-smart-lithium.ppm");
    u.sel = 3; page(s, u, o, in, "test/out/58e-dc-meter.ppm");
    scr::lang = scr::LANG_SV; u.sel = 1; page(s, u, o, in, "test/out/58f-inverter-sv.ppm"); scr::lang = scr::LANG_EN;
    u = screen::Ui(); u.page = screen::P_MENU; u.view = screen::V_LIST; u.group = 4;  // Loads
    page(s, u, o, in, "test/out/58g-loads-group.ppm");
  }
  return 0;
}
