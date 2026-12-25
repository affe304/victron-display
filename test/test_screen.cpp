// What the screen and the voice make of the values. Plain C++:
// What the screen and the voice make of the values. Plain C++, see test/run_tests.sh
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "announce.h"
#include "screen_model.h"
#include "demo.h"

static int bad = 0, ok = 0;
#define CHECK(x) do { if (x) ok++; else { bad++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

struct Pack {
  uint8_t b[16] = {};
  void put(int start, int n, uint32_t v) { for (int i = 0; i < n; i++) if (v >> i & 1) b[(start + i) >> 3] |= 1 << ((start + i) & 7); }
};
static uint32_t s16(double v, double k) { return (uint16_t)(int16_t)lround(v / k); }
struct Holder { vble::Decoded dec; Pack p; scr::Dev d; };
static Holder H[64];
static int nh = 0;
static scr::Dev mk(const char* name, uint8_t rt, const Pack& p, uint32_t age = 1000) {
  Holder& h = H[nh++];
  h.p = p;
  bool psu = false;
  vble::decode(rt, h.p.b, 16, psu, h.dec);
  h.d.name = name; h.d.rt = rt; h.d.age = age; h.d.heard = age; h.d.dec = &h.dec; h.d.plain = h.p.b; h.d.plainLen = 16;
  return h.d;
}
static Pack shunt(double soc) {
  Pack p; p.put(0, 16, 0xFFFF); p.put(16, 16, s16(13.2, .01)); p.put(64, 2, 3); p.put(66, 22, (uint32_t)(-5000) & 0x3FFFFF);
  p.put(88, 20, 100); p.put(108, 10, (uint32_t)lround(soc * 10)); return p;
}
static Pack shuntStart(double soc, double starter) {  // the aux input on the starter battery
  Pack p; p.put(0, 16, 0xFFFF); p.put(16, 16, s16(13.2, .01)); p.put(48, 16, s16(starter, .01)); p.put(64, 2, 0);
  p.put(66, 22, (uint32_t)(-5000) & 0x3FFFFF); p.put(88, 20, 100); p.put(108, 10, (uint32_t)lround(soc * 10)); return p;
}
static Pack xs(int st, int err, double io, uint32_t off) {
  Pack p; p.put(0, 8, st); p.put(8, 8, err); p.put(16, 16, s16(14.1, .01)); p.put(32, 16, s16(io, .1)); p.put(48, 16, 1390);
  p.put(64, 16, 230); p.put(80, 32, off); return p;
}
static Pack dcdc(int st, uint32_t off) {  // Orion-Tr: state, error, input, output, off reason
  Pack p; p.put(0, 8, st); p.put(8, 8, 0); p.put(16, 16, 1395); p.put(32, 16, s16(13.5, .01)); p.put(48, 32, off); return p;
}
static Pack bms(int err, int k = -1, int lvl = 1, int atd = 1) {
  Pack p; p.put(0, 8, err); p.put(8, 16, 0xFFFF); p.put(24, 16, s16(13.3, .01)); p.put(40, 16, s16(-3.1, .1));
  p.put(56, 2, 1); p.put(58, 2, 1); p.put(60, 2, atd); p.put(62, 2, 2);
  for (int i = 0; i < 9; i++) p.put(72 + 2 * i, 2, i == k ? lvl : 1);
  p.put(90, 10, 790); p.put(100, 20, 120); p.put(120, 7, 58); return p;
}
static bool has(const ann::Out& o, uint8_t id) { for (int i = 0; i < o.n; i++) if (o.ids[i] == id) return true; return false; }

int main() {
  char t[64];
  scr::fmt(t, sizeof(t), true, -1234.56, 1, "W"); CHECK(!strcmp(t, "−1 234,6 W"));
  scr::fmt(t, sizeof(t), true, -0.04, 1, "A"); CHECK(!strcmp(t, "0,0 A"));
  scr::fmt(t, sizeof(t), false, 0, 1, "V"); CHECK(!strcmp(t, "– V"));
  {  // products the boat in the other tests does not have: an inverter (its state and alarms) and a Smart Lithium
    Pack inv; inv.put(0, 8, 9); inv.put(8, 16, 0); inv.put(24, 16, 1290); inv.put(40, 16, 350); inv.put(56, 15, 23012); inv.put(71, 11, 15);
    scr::Summary s = scr::summary(mk("Phoenix", 0x03, inv));
    CHECK(s.level == scr::L_OK && !strcmp(s.head, "On") && strstr(s.line, "12,90 V") && strstr(s.line, "230 V AC") && strstr(s.line, "350 VA"));
    inv.put(8, 16, 0x100);  // overload
    s = scr::summary(mk("Phoenix", 0x03, inv));
    CHECK(s.level == scr::L_BAD && !strcmp(s.head, "Alarm") && !strcmp(s.line, "Alarm: overload"));
    Pack li;
    const uint8_t raw[16] = {0, 0, 0, 6, 0, 0, 'G', 0xa3, 0xd1, 'h', ',', 0x1a, 0x8d, 'P', 0x0a, 0xcd};
    memcpy(li.b, raw, 16);
    s = scr::summary(mk("Smart Lithium", 0x05, li));
    CHECK(s.level == scr::L_OK && strstr(s.line, "26,40 V") && strstr(s.line, "37 °C") && strstr(s.line, "3,29–3,31 V"));
    Pack dm;  // a DC meter with its low voltage alarm
    dm.put(0, 16, 3); dm.put(16, 16, 1200); dm.put(32, 16, 1); dm.put(64, 2, 3); dm.put(66, 22, (uint32_t)(-2000) & 0x3FFFFF);
    s = scr::summary(mk("Fridge", 0x0D, dm));
    CHECK(s.level == scr::L_BAD && !strcmp(s.line, "Alarm: low voltage"));
  }

  // batteries: the most important message wins
  scr::BatState b = scr::battery(mk("B", 0x0A, bms(0)));
  CHECK(b.level == scr::L_OK && !strcmp(b.head, "OK") && strstr(b.line, "79 %") && strstr(b.line, "18 °C"));
  b = scr::battery(mk("B", 0x0A, bms(44, 6, 2)));
  CHECK(b.level == scr::L_BAD && strstr(b.line, "E-B44"));
  b = scr::battery(mk("B", 0x0A, bms(0, 0, 3)));
  CHECK(b.level == scr::L_BAD && strstr(b.line, "A-B01") && strstr(b.line, "Low cell voltage"));
  b = scr::battery(mk("B", 0x0A, bms(0, 6, 2)));
  CHECK(b.level == scr::L_WARN && strstr(b.line, "W-B07"));
  b = scr::battery(mk("B", 0x0A, bms(0, -1, 1, 2)));
  CHECK(b.level == scr::L_WARN && !strcmp(b.head, "Discharge off"));
  b = scr::battery(mk("B", 0x0A, bms(0), 60000));
  CHECK(b.level == scr::L_BAD && !strcmp(b.head, "Not heard") && strstr(b.line, "60 s"));
  scr::Dev w = mk("B", 0x0A, bms(0)); w.wrongKey = true;
  CHECK(scr::battery(w).level == scr::L_BAD);
  scr::lang = scr::LANG_SV;
  b = scr::battery(mk("B", 0x0A, bms(0, 0, 3)));
  CHECK(!strcmp(b.head, "Larm") && strstr(b.line, "Låg cellspänning"));
  scr::lang = scr::LANG_FI;
  b = scr::battery(mk("B", 0x0A, bms(0, 0, 3)));
  CHECK(!strcmp(b.head, "Hälytys") && strstr(b.line, "Matala kennojännite"));
  CHECK(!strcmp(scr::stateText(5), "Ylläpito") && !strcmp(scr::langName(scr::LANG_FI), "Suomi"));
  scr::lang = scr::LANG_EN;

  // the Orion XS together
  scr::Dev d[4] = {mk("S", 0x02, shunt(78.4)), mk("X1", 0x0F, xs(3, 0, 21.3, 0)), mk("X2", 0x0F, xs(4, 0, 20.8, 0)),
                   mk("T", 0x04, Pack())};
  d[3].charges = scr::CH_OTHER;  // the Orion-Tr charges another battery: not part of the engine's charging
  scr::Motor m = scr::motor(d, 4);
  CHECK(m.units == 2 && m.liveUnits == 2 && m.charging && fabs(m.amps - 42.1) < 0.01 && strstr(m.state, "Bulk / Absorption"));
  d[1] = mk("X1", 0x0F, xs(0, 0, 0, 0x80)); d[2] = mk("X2", 0x0F, xs(0, 0, 0, 0x01));
  m = scr::motor(d, 4);
  CHECK(m.engineOff && !m.charging && m.hasIn && fabs(m.inV - 13.9) < 0.01);
  d[2] = mk("X2", 0x0F, xs(3, 17, 10, 0));
  m = scr::motor(d, 4);
  CHECK(m.charging && !m.engineOff && m.level == scr::L_BAD && strstr(m.problem, "Charger too hot"));
  d[2].age = scr::NEVER;
  m = scr::motor(d, 4);
  CHECK(m.liveUnits == 1 && m.level == scr::L_WARN && strstr(m.problem, "X2"));
  // as on the Cerbo, a DC-DC charger charges the service battery from the engine unless set otherwise
  {
    scr::Dev e[3] = {mk("X1", 0x0F, xs(3, 0, 21.3, 0)), mk("X2", 0x0F, xs(3, 0, 20.8, 0)), mk("T", 0x04, dcdc(3, 0))};
    m = scr::motor(e, 3);
    CHECK(m.units == 3 && m.charging && m.blindCharging && fabs(m.amps - 42.1) < 0.01 && m.unitN == 2);
    CHECK(scr::engineCharger(e[2]) && scr::engineCharger(e[0]));
    e[2].charges = scr::CH_OTHER;
    e[1].charges = scr::CH_OTHER;
    m = scr::motor(e, 3);
    CHECK(m.units == 1 && !m.blindCharging && fabs(m.amps - 21.3) < 0.01 && !scr::engineCharger(e[2]));
    scr::Dev f[2] = {mk("X1", 0x0F, xs(0, 0, 0, 0x80)), mk("T", 0x04, dcdc(0, 0x80))};
    m = scr::motor(f, 2);
    CHECK(m.engineOff && !m.charging);  // both off with the engine
  }

  // the time to go, calmer
  {
    scr::TtgCalm c;
    CHECK(isnan(c.update(false, 0, 0)));
    CHECK(fabs(c.update(true, 10 * 3600, 1000) - 10 * 3600) < 1);  // the first figure as it is
    // the fridge on and off every minute: the SmartShunt says 10 h, then 5 h, and so on
    double lo = 1e9, hi = 0;
    for (int k = 1; k <= 60; k++) {
      double r = c.update(true, k % 2 ? 5 * 3600 : 10 * 3600, 1000 + k * 60000);
      if (k > 20) lo = r < lo ? r : lo, hi = r > hi ? r : hi;
    }
    CHECK(lo > 6.0 * 3600 && hi < 7.4 * 3600);  // near 6 h 40 min, not 5 to 10 h
    // a bigger load comes on for good: from 10 h to 5 h, most of the way in 15 minutes
    scr::TtgCalm d;
    d.update(true, 10 * 3600, 0);
    double r5 = 0, r15 = 0;
    for (int k = 1; k <= 15 * 60; k++) {
      double r = d.update(true, 5 * 3600, k * 1000);
      if (k == 300) r5 = r;
      if (k == 900) r15 = r;
    }
    CHECK(r5 < 6.5 * 3600 && r5 > 5.6 * 3600 && r15 < 5.3 * 3600);
    // a minute of charging keeps it; three minutes start over
    CHECK(isnan(d.update(false, 0, 901000)) && isnan(d.update(false, 0, 960000)));
    CHECK(fabs(d.update(true, 8 * 3600, 961000) - 8 * 3600) > 1800);
    d.update(false, 0, 962000);
    d.update(false, 0, 1150000);
    CHECK(fabs(d.update(true, 8 * 3600, 1151000) - 8 * 3600) < 1);
    CHECK(scr::ttgRounded(42 * 60 + 20) == 42 * 60 && scr::ttgRounded(5 * 3600 + 32 * 60) == 5 * 3600 + 30 * 60 &&
          scr::ttgRounded(26 * 3600 + 7 * 60) == 26 * 3600 && scr::ttgRounded(3 * 86400 + 5 * 3600 + 40 * 60) == 3 * 86400 + 6 * 3600);
  }

  // the demo: made-up devices that the screen's own code reads like real ones
  {
    static scr::Dev dv[10];
    int k = demo::devices(40000, dv, 10);  // at anchor
    scr::Shunt sh = scr::shunt(dv, k);
    scr::Motor mo = scr::motor(dv, k);
    CHECK(k == 10 && sh.found && sh.valid && sh.hasA && sh.amps < -1 && sh.hasTtg && sh.hasStarter && mo.engineOff);
    demo::devices(130000, dv, 10);  // the engine running
    mo = scr::motor(dv, k);
    sh = scr::shunt(dv, k);
    CHECK(mo.charging && mo.liveUnits == 2 && mo.amps > 40 && sh.amps > 20 && !mo.engineOff);
    demo::devices(200000, dv, 10);  // the sun, and a warning from SuperPack 3
    scr::Solar so = scr::solar(dv, k);
    CHECK(so.liveUnits == 2 && so.watts > 200 && so.charging && scr::summary(dv[6]).level == scr::L_WARN);
    CHECK(scr::summary(dv[4]).level == scr::L_OK && scr::summary(dv[3]).level <= scr::L_INFO);
    static hist::Series hs;
    demo::series(hist::Q_SOC, 7 * 86400, 1766415600, 400, hs);
    CHECK(hs.any && hs.socMin > 20 && hs.socMax <= 100 && hs.socMax - hs.socMin > 20);
    demo::series(hist::Q_ENG, 86400, 0, 400, hs);
    CHECK(hs.any && hs.engS == 5400 && hs.engPeak > 55);
  }

  // the solar chargers together
  {
    auto mppt = [](int st, int err, double a, double kwh, double w) {
      Pack p; p.put(0, 8, st); p.put(8, 8, err); p.put(16, 16, 1342); p.put(32, 16, (uint32_t)lround(a * 10));
      p.put(48, 16, (uint32_t)lround(kwh * 100)); p.put(64, 16, (uint32_t)lround(w)); p.put(80, 9, 0x1FF); return p;
    };
    scr::Dev e[3] = {mk("S", 0x02, shunt(78.4)), mk("M1", 0x01, mppt(3, 0, 14.6, 1.24, 196)), mk("M2", 0x01, mppt(5, 0, 8.3, 0.71, 112))};
    scr::Solar so = scr::solar(e, 3);
    CHECK(so.units == 2 && so.liveUnits == 2 && so.charging && fabs(so.watts - 308) < 0.01 && fabs(so.amps - 22.9) < 0.01 &&
          fabs(so.yieldKWh - 1.95) < 0.001 && !strcmp(so.state, "Bulk / Float") && !*so.problem);
    e[2] = mk("M2", 0x01, mppt(3, 0x21, 0, 0.71, 0));
    so = scr::solar(e, 3);
    CHECK(so.level == scr::L_BAD && strstr(so.problem, "M2") && !strcmp(so.state, "Bulk"));
    e[2].age = scr::NEVER;
    so = scr::solar(e, 3);
    CHECK(so.liveUnits == 1 && so.level == scr::L_WARN && strstr(so.problem, "M2") && fabs(so.watts - 196) < 0.01);
    CHECK(scr::solar(d, 4).units == 0);
  }

  scr::Shunt s = scr::shunt(d, 4);
  CHECK(s.found && s.valid && fabs(s.soc - 78.4) < 0.01);
  CHECK(s.hasAh && fabs(s.ah + 10.0) < 0.01);  // consumed since full, for the overview's battery

  // the voice
  d[1] = mk("X1", 0x0F, xs(3, 0, 21.3, 0)); d[2] = mk("X2", 0x0F, xs(3, 0, 20.8, 0));
  ann::Out o;
  ann::status(d, 4, o);
  CHECK(o.n == 6 && o.ids[0] == V_BATTERY_AT && o.ids[1] == 78 && o.ids[2] == V_PERCENT && o.ids[3] == V_ENGINE_CHARGING &&
        o.ids[4] == 42 && o.ids[5] == V_AMPS);

  scr::Dev e[6] = {mk("S", 0x02, shunt(35)), mk("B1", 0x0A, bms(0)), mk("B2", 0x0A, bms(0)), mk("X1", 0x0F, xs(3, 0, 20, 0)),
                   mk("B3", 0x0A, bms(0)), mk("B4", 0x0A, bms(0))};
  uint64_t macs[6] = {1, 2, 3, 4, 5, 6};
  ann::Watch wa;
  o = ann::Out(); ann::watch(wa, e, macs, 6, true, o); CHECK(o.n == 0);  // all well: quiet
  e[4] = mk("B3", 0x0A, bms(0, 0, 3));                                    // battery 3 in alarm
  o = ann::Out(); ann::watch(wa, e, macs, 6, true, o);
  CHECK(o.n == 4 && o.ids[0] == V_ALARM && o.ids[1] == V_BATTERY && o.ids[2] == 3 && o.ids[3] == V_LOW_CELL);
  o = ann::Out(); ann::watch(wa, e, macs, 6, true, o); CHECK(o.n == 0);   // said once
  e[3] = mk("X1", 0x0F, xs(2, 17, 0, 0));                                 // charger 1 fault
  o = ann::Out(); ann::watch(wa, e, macs, 6, true, o);
  CHECK(o.n == 4 && o.ids[0] == V_ERROR && o.ids[1] == V_CHARGER && o.ids[2] == 1 && o.ids[3] == V_CHARGER_FAULT);
  e[0] = mk("S", 0x02, shunt(29.5));                                      // below 30 %
  o = ann::Out(); ann::watch(wa, e, macs, 6, true, o);
  CHECK(has(o, V_BATTERY_AT) && has(o, 30) && !has(o, V_WARNING));       // 29.5 rounds to 30
  e[0] = mk("S", 0x02, shunt(31));                                        // back up a little: no repeat
  o = ann::Out(); ann::watch(wa, e, macs, 6, true, o); CHECK(o.n == 0);
  e[0] = mk("S", 0x02, shunt(29));
  o = ann::Out(); ann::watch(wa, e, macs, 6, true, o); CHECK(o.n == 0);
  e[0] = mk("S", 0x02, shunt(9));
  o = ann::Out(); ann::watch(wa, e, macs, 6, true, o); CHECK(has(o, V_WARNING) && has(o, 9));
  // never heard since the start: not announced
  scr::Dev q[1] = {mk("B9", 0x0A, bms(0))}; q[0].age = scr::NEVER; q[0].dec = nullptr;
  uint64_t qm[1] = {9};
  ann::Watch wq;
  o = ann::Out(); ann::watch(wq, q, qm, 1, true, o); CHECK(o.n == 0);
  // heard, then silent
  q[0] = mk("B9", 0x0A, bms(0));
  o = ann::Out(); ann::watch(wq, q, qm, 1, true, o); CHECK(o.n == 0);
  q[0].age = 25000;
  o = ann::Out(); ann::watch(wq, q, qm, 1, true, o); CHECK(o.n == 4 && o.ids[3] == V_NOT_HEARD);

  // the low state of charge alarm at 20 %: beep and words, again after 5 minutes, quiet after a tap,
  // over only 3 % above the level; the 20 % and 10 % steps are left to it
  {
    scr::Dev a[1] = {mk("S", 0x02, shunt(25))};
    uint64_t am[1] = {1};
    ann::Watch w;
    w.alarmLevel = 20;
    auto run = [&](uint32_t now) { o = ann::Out(); ann::watch(w, a, am, 1, true, o); ann::socAlarm(w, a, 1, now, true, o); };
    run(1000); CHECK(o.n == 0 && !w.alarmOn);
    a[0] = mk("S", 0x02, shunt(19.6));
    run(2000); CHECK(w.alarmOn && o.n == 5 && o.ids[0] == V_BEEP && o.ids[1] == V_ALARM && o.ids[3] == 20);
    run(3000); CHECK(o.n == 0);                                   // not again at once
    run(2000 + 5 * 60000); CHECK(o.n == 5 && o.ids[0] == V_BEEP);  // after 5 minutes
    ann::acknowledge(w);
    run(2000 + 11 * 60000); CHECK(o.n == 0 && w.alarmOn && w.alarmAcked);  // silenced
    a[0] = mk("S", 0x02, shunt(9));
    run(2000 + 12 * 60000); CHECK(o.n == 0);                      // the 10 % step: the alarm's, and silenced
    a[0] = mk("S", 0x02, shunt(22));
    run(2000 + 13 * 60000); CHECK(w.alarmOn);                     // under 23 %: still on
    a[0] = mk("S", 0x02, shunt(23.5));
    run(2000 + 14 * 60000); CHECK(!w.alarmOn && !w.alarmAcked);
    a[0] = mk("S", 0x02, shunt(18));
    run(2000 + 15 * 60000); CHECK(w.alarmOn && o.n > 0 && o.ids[0] == V_BEEP);  // a new alarm
    w.alarmLevel = 0;
    run(2000 + 16 * 60000); CHECK(!w.alarmOn && !has(o, V_BEEP));  // switched off
  }

  // the starter battery's alarm: a minute under the level, not the engine being cranked
  {
    ann::Watch w;
    w.startLevel = 120;
    ann::Out o;
    scr::Dev lo[1] = {mk("S", 0x02, shuntStart(80, 11.82))};
    ann::startAlarm(w, lo, 1, 10000, true, o);
    CHECK(!w.startOn && o.n == 0);
    ann::startAlarm(w, lo, 1, 40000, true, o);  // 30 s: a start of the engine could do that
    CHECK(!w.startOn && o.n == 0);
    scr::Dev ok1[1] = {mk("S", 0x02, shuntStart(80, 12.55))};
    ann::startAlarm(w, ok1, 1, 45000, true, o);  // back up: counted again from the start
    ann::startAlarm(w, lo, 1, 50000, true, o);
    ann::startAlarm(w, lo, 1, 100000, true, o);
    CHECK(!w.startOn);
    ann::startAlarm(w, lo, 1, 111000, true, o);  // over a minute under 12,0 V
    CHECK(w.startOn && o.n == 7 && o.ids[0] == V_BEEP && o.ids[2] == V_STARTER_AT && o.ids[3] == 11 &&
          o.ids[4] == V_POINT && o.ids[5] == 8 && o.ids[6] == V_VOLTS);
    ann::Out o2;
    ann::startAlarm(w, lo, 1, 150000, true, o2);  // not again within 5 minutes
    CHECK(o2.n == 0);
    ann::acknowledge(w);
    ann::startAlarm(w, lo, 1, 500000, true, o2);  // silenced
    CHECK(w.startOn && w.startAcked && o2.n == 0);
    scr::Dev mid[1] = {mk("S", 0x02, shuntStart(80, 12.12))};
    ann::startAlarm(w, mid, 1, 510000, true, o2);  // 0,2 V over the level to end it
    CHECK(w.startOn);
    ann::startAlarm(w, ok1, 1, 520000, true, o2);
    CHECK(!w.startOn && !w.startAcked);
    scr::Dev none[1] = {mk("S", 0x02, shunt(80))};  // no starter battery on the aux input: no alarm
    ann::Watch w2;
    w2.startLevel = 120;
    for (uint32_t t = 0; t < 200000; t += 10000) ann::startAlarm(w2, none, 1, t, true, o2);
    CHECK(!w2.startOn);
  }

  printf("%d passed, %d failed\n", ok, bad);
  return bad != 0;
}
