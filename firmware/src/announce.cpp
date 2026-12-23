#include "announce.h"

#include <math.h>

namespace ann {
namespace {

void number(Out& o, long v) {
  if (v < 0) v = 0;
  if (v > 100) v = 100;
  o.add((uint8_t)v);
}

// The fault of one device as {prefix, reason}. code 0 = nothing to say.
struct Fault { uint8_t prefix, reason, code; };

Fault fault(const scr::Dev& d) {
  Fault f{0, 0, 0};
  if (d.wrongKey) return {V_WARNING, V_WRONG_KEY, 1};
  // "not heard" only once it has been heard, so that a start does not list everything; a shore power
  // charger goes quiet whenever the boat leaves the shore power, which is no fault
  if (d.age != scr::NEVER && d.age >= scr::LIVE_MS) {
    if (d.rt == vble::REC_AC_CHARGER) return f;
    return {V_WARNING, V_NOT_HEARD, 2};
  }
  if (!scr::live(d)) return f;
  double e = 0;
  if (d.rt == vble::REC_BMS) {
    if (scr::get(d, "/ErrorCode", e) && e != 0) {
      int c = (int)e;
      uint8_t r = c == 44 ? V_SAFETY_LOCK : c == 11 ? V_HW_ERROR : c == 42 ? V_HIGH_CELL
                : c == 25 || c == 35 ? V_PRECHARGE : c == 43 ? V_EXT_DISCONNECT : V_SEE_APP;
      return {V_ERROR, r, (uint8_t)(10 + (c & 0x7F))};
    }
    static const uint8_t R[9] = {V_LOW_CELL, V_HIGH_CURRENT, V_HIGH_BMS_TEMP, V_CONTACTOR, V_CELLS_LOST,
                                 V_LOAD_WILL, V_LOW_SOC, V_LOW_BANK, V_HIGH_TEMP};
    int worst = 0, k = -1;
    for (int i = 0; i < 9; i++) {
      int bit = 72 + 2 * i;
      if (!d.plain || bit + 2 > d.plainLen * 8) break;
      int v = (d.plain[bit >> 3] >> (bit & 7)) & 3;
      if (v > worst && v >= 2) worst = v, k = i;
    }
    if (k >= 0) {
      uint8_t r = k == 5 && worst == 3 ? V_LOAD_OFF : R[k];
      return {(uint8_t)(worst == 3 ? V_ALARM : V_WARNING), r, (uint8_t)(140 + 2 * k + (worst == 3))};
    }
    int atd = d.plain && d.plainLen * 8 >= 62 ? (d.plain[60 >> 3] >> (60 & 7)) & 3 : 0;
    if (atd >= 2) return {V_WARNING, V_DISCHARGE_OFF, 170};
    return f;
  }
  if (scr::isCharger(d.rt)) {
    double st = 0;
    if ((scr::get(d, "/ErrorCode", e) && e != 0) || (scr::get(d, "/State", st) && st == 2))
      return {V_ERROR, V_CHARGER_FAULT, (uint8_t)(180 + ((int)e & 0x3F))};
  }
  return f;
}

}  // namespace

void status(const scr::Dev* d, int n, Out& o) {
  scr::Shunt s = scr::shunt(d, n);
  if (s.found && s.valid) {
    o.add(V_BATTERY_AT);
    number(o, lround(s.soc));
    o.add(V_PERCENT);
  } else if (s.found) {
    o.add(V_NO_SHUNT);
  }
  scr::Motor m = scr::motor(d, n);
  if (!m.units || !m.liveUnits) return;
  if (m.engineOff || !m.charging) {
    o.add(V_ENGINE_OFF);
  } else if (m.hasA) {
    o.add(V_ENGINE_CHARGING);
    number(o, lround(m.amps));
    o.add(V_AMPS);
  }
}

void watch(Watch& w, const scr::Dev* d, const uint64_t* macs, int n, bool ready, Out& o) {
  if (n > 16) n = 16;
  int bat = 0, chg = 0;
  for (int i = 0; i < n; i++) {
    bool isBat = d[i].rt == vble::REC_BMS, isChg = scr::isCharger(d[i].rt);
    int num = isBat ? ++bat : isChg ? ++chg : 0;
    if (w.key[i] != macs[i]) {  // another device in this place: nothing said about it yet
      w.key[i] = macs[i];
      w.code[i] = 0;
    }
    Fault f = fault(d[i]);
    if (f.code == w.code[i]) continue;
    if (!ready) continue;  // wait, so that a start is quiet while the devices are found
    w.code[i] = f.code;
    if (!f.code || !num || o.n > MAX - 5) continue;
    o.add(f.prefix);
    o.add(isBat ? V_BATTERY : V_CHARGER);
    number(o, num);
    o.add(f.reason);
  }
  // the state of charge falling below 30, 20 and 10 %, with 3 % to come back
  scr::Shunt s = scr::shunt(d, n);
  if (!s.valid) return;
  int step = s.soc < 10 ? 3 : s.soc < 20 ? 2 : s.soc < 30 ? 1 : 0;
  if (w.socStep < 0) {
    w.socStep = step;
    return;
  }
  if (step > w.socStep) {
    w.socStep = step;
    static const int AT[4] = {100, 30, 20, 10};
    if (!ready || (w.alarmLevel && AT[step] <= w.alarmLevel)) return;  // the alarm speaks there
    if (step == 3) o.add(V_WARNING);
    o.add(V_BATTERY_AT);
    number(o, lround(s.soc));
    o.add(V_PERCENT);
  } else if (step < w.socStep) {
    static const int LINE[4] = {0, 30, 20, 10};
    if (s.soc >= LINE[w.socStep] + 3) w.socStep = step;  // charged again, 3 % past the line
  }
}

void socAlarm(Watch& w, const scr::Dev* d, int n, uint32_t now, bool ready, Out& o) {
  if (!w.alarmLevel) {
    w.alarmOn = w.alarmAcked = false;
    return;
  }
  scr::Shunt s = scr::shunt(d, n);
  if (!s.valid) return;  // not heard just now: keep the state
  if (!w.alarmOn && s.soc < w.alarmLevel) {
    w.alarmOn = true;
    w.alarmAcked = false;
    w.alarmAt = 0;
  } else if (w.alarmOn && s.soc >= w.alarmLevel + 3) {
    w.alarmOn = w.alarmAcked = false;
    return;
  }
  if (!w.alarmOn || w.alarmAcked || !ready) return;
  if (w.alarmAt && now - w.alarmAt < 5 * 60000UL) return;
  w.alarmAt = now ? now : 1;
  o.add(V_BEEP);
  o.add(V_ALARM);
  o.add(V_BATTERY_AT);
  number(o, lround(s.soc));
  o.add(V_PERCENT);
}

void startAlarm(Watch& w, const scr::Dev* d, int n, uint32_t now, bool ready, Out& o) {
  if (!w.startLevel) {
    w.startOn = w.startAcked = false;
    w.startBelow = 0;
    return;
  }
  scr::Shunt s = scr::shunt(d, n);
  if (!s.found || !s.hasStarter) return;  // not heard just now, or no starter battery on the aux input: keep the state
  const double level = w.startLevel / 10.0;
  if (!w.startOn) {
    if (s.starterV >= level) {
      w.startBelow = 0;
      return;
    }
    if (!w.startBelow) w.startBelow = now ? now : 1;
    if (now - w.startBelow < 60000UL) return;  // a minute under it: not the engine being started
    w.startOn = true;
    w.startAcked = false;
    w.startAt = 0;
  } else if (s.starterV >= level + 0.2) {
    w.startOn = w.startAcked = false;
    w.startBelow = 0;
    return;
  }
  if (w.startAcked || !ready) return;
  if (w.startAt && now - w.startAt < 5 * 60000UL) return;
  w.startAt = now ? now : 1;
  long t = lround(s.starterV * 10);  // "11 point 8 volts"
  o.add(V_BEEP);
  o.add(V_ALARM);
  o.add(V_STARTER_AT);
  number(o, t / 10);
  o.add(V_POINT);
  number(o, t % 10);
  o.add(V_VOLTS);
}

void acknowledge(Watch& w) {
  if (w.alarmOn) w.alarmAcked = true;
  if (w.startOn) w.startAcked = true;
}

}  // namespace ann
