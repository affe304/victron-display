#include "screen_model.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace scr {

uint8_t lang = LANG_EN;

void fmt(char* out, size_t n, bool valid, double v, int dec, const char* unit) {
  char num[32];
  if (!valid) {
    snprintf(out, n, "–%s%s", unit && *unit ? " " : "", unit ? unit : "");
    return;
  }
  if (fabs(v) < 0.5 * pow(10, -dec)) v = 0;  // no "−0,0"
  snprintf(num, sizeof(num), "%.*f", dec, fabs(v));
  for (char* p = num; *p; p++)
    if (*p == '.') *p = ',';
  char grouped[40];
  size_t len = strlen(num), intLen = strcspn(num, ",");
  size_t k = 0;
  for (size_t i = 0; i < len && k < sizeof(grouped) - 2; i++) {
    if (i && i < intLen && (intLen - i) % 3 == 0) grouped[k++] = ' ';
    grouped[k++] = num[i];
  }
  grouped[k] = 0;
  snprintf(out, n, "%s%s%s%s", v < 0 ? "−" : "", grouped, unit && *unit ? " " : "", unit ? unit : "");
}

bool get(const Dev& d, const char* path, double& v) {
  if (!d.dec) return false;
  const vble::Item* i = d.dec->find(path);
  if (!i || !i->valid) return false;
  v = i->value;
  return true;
}

bool live(const Dev& d) { return d.dec && d.age != NEVER && d.age < LIVE_MS && !d.wrongKey; }

bool isCharger(uint8_t rt) {
  return rt == vble::REC_ORION_XS || rt == vble::REC_DCDC || rt == vble::REC_SOLAR || rt == vble::REC_AC_CHARGER;
}

const char* stateText(int s) {
  switch (s) {
    case 0: return tr("Off");
    case 1: return tr("Low power");
    case 2: return tr("Fault");
    case 3: return tr("Bulk");
    case 4: return tr("Absorption");
    case 5: return tr("Float");
    case 6: return tr("Storage");
    case 7: return tr("Equalize");
    case 9: return tr("On");
    case 11: return tr("Power supply");
    case 245: return tr("Starting");
    case 246: return tr("Repeated absorption");
    case 247: return tr("Equalize");
    case 248: return "BatterySafe";
    case 252: return tr("External control");
  }
  return tr("Unknown state");
}

static bool charging(int s) { return (s >= 3 && s <= 7) || s == 246 || s == 247 || s == 252; }

void chargerError(char* out, size_t n, int c) {
  const char* t = nullptr;
  switch (c) {
    case 1: t = tr("Battery temperature too high"); break;
    case 2: t = tr("Battery voltage too high"); break;
    case 3: case 4: case 5: t = tr("Temperature sensor fault"); break;
    case 6: case 7: case 8: t = tr("Voltage sense fault"); break;
    case 11: t = tr("High battery ripple"); break;
    case 14: t = tr("Battery temperature too low"); break;
    case 17: t = tr("Charger too hot"); break;
    case 18: t = tr("Charger over current"); break;
    case 20: t = tr("Bulk time limit exceeded"); break;
    case 21: t = tr("Current sensor fault"); break;
    case 22: case 23: t = tr("Internal temperature sensor fault"); break;
    case 24: t = tr("Fan failure"); break;
    case 26: t = tr("Terminals overheated"); break;
    case 27: t = tr("Short circuit"); break;
    case 28: t = tr("Power stage fault"); break;
    case 29: t = tr("Over-charge protection"); break;
    case 33: t = tr("Input voltage too high"); break;
    case 34: t = tr("Input current too high"); break;
    case 35: t = tr("Input power too high"); break;
    case 38: t = tr("Input shut down: battery voltage too high"); break;
    case 39: t = tr("Input shut down: current while off"); break;
    case 40: t = tr("Input failed to shut down"); break;
    case 65: t = tr("Communication warning"); break;
    case 66: t = tr("Incompatible device in the network"); break;
    case 67: t = tr("Lost contact with the BMS"); break;
    case 68: case 69: case 70: case 71: t = tr("VE.Smart network misconfigured"); break;
    case 114: t = tr("Processor too hot"); break;
    case 116: t = tr("Calibration lost"); break;
    case 117: t = tr("Wrong firmware"); break;
    case 119: t = tr("Settings lost"); break;
    case 121: t = tr("Tester fail"); break;
    case 200: case 201: t = tr("Internal DC voltage fault"); break;
    case 202: t = tr("Ground fault sensor fault"); break;
    case 203: case 205: case 212: case 215: t = tr("Internal supply fault"); break;
  }
  if (t) snprintf(out, n, tr("Error %d: %s"), c, t);
  else snprintf(out, n, tr("Error %d, see VictronConnect"), c);
}

void offReason(char* out, size_t n, uint32_t r) {
  const struct { uint32_t bit; const char* t; } R[] = {
      {0x80, tr("Engine off")},
      {0x01, tr("No input voltage")},
      {0x40, tr("Switched off by the BMS")},
      {0x10, tr("Protection active")},
      {0x08, tr("Switched off by the remote input")},
      {0x02, tr("Switched off with the switch")},
      {0x04, tr("Switched off in the app")},
      {0x100, tr("Checking the input voltage")},
      {0x20, tr("Out of prepaid credit")},
  };
  out[0] = 0;
  for (auto& x : R) {
    if (!(r & x.bit)) continue;
    size_t l = strlen(out);
    snprintf(out + l, n - l, "%s%s", l ? " · " : "", x.t);
  }
}

void bmsError(char* out, size_t n, int c) {
  const char* t = nullptr;
  switch (c) {
    case 1: t = tr("Battery configuration invalid"); break;
    case 9: t = tr("Battery voltage not allowed"); break;
    case 11: t = tr("Hardware error. Contact your dealer"); break;
    case 25: t = tr("Pre-charge error. Disconnect some loads"); break;
    case 35: t = tr("Pre-charge timeout"); break;
    case 36: t = tr("ATC/ATD failure"); break;
    case 42: t = tr("High cell voltage"); break;
    case 43: t = tr("External disconnection signal. Disconnect the battery"); break;
    case 44: t = tr("Battery safety lock. Check the cell voltages"); break;
    case 116: t = tr("Calibration lost"); break;
    case 119: t = tr("Settings lost"); break;
  }
  if (t) snprintf(out, n, "E-B%02d %s", c, t);
  else snprintf(out, n, tr("E-B%02d, see VictronConnect"), c);
}

// 2-bit fields of the BMS record: 0 not available, 1 ok, 2 warning, 3 alarm
// (IO: 1 on, 2 or 3 off). Returns 0 when the field is outside the payload.
static int bms2(const Dev& d, int bit) {
  if (!d.plain || bit + 2 > d.plainLen * 8) return 0;
  return (d.plain[bit >> 3] >> (bit & 7)) & 3;
}

static void agoText(char* out, size_t n, uint32_t ms) {
  uint32_t s = ms / 1000;
  if (s < 90) snprintf(out, n, "%u s", (unsigned)s);
  else if (s < 5400) snprintf(out, n, "%u min", (unsigned)((s + 30) / 60));
  else snprintf(out, n, "%u h", (unsigned)((s + 1800) / 3600));
}

static void append(char* out, size_t n, const char* t) {
  size_t l = strlen(out);
  if (l + 1 < n) snprintf(out + l, n - l, "%s%s", l ? " · " : "", t);
}

// Common reasons for not showing values. True when one of them applies.
static bool silent(const Dev& d, Level& lv, char* head, size_t hn, char* line, size_t ln) {
  char ago[16];
  lv = L_OK;
  if (hn) *head = 0;
  if (ln) *line = 0;
  if (d.wrongKey) {
    lv = L_BAD;
    snprintf(head, hn, "%s", tr("Wrong key"));
    snprintf(line, ln, "%s", tr("The key does not fit. Copy it again in VictronConnect."));
    return true;
  }
  if (d.readoutOff) {
    lv = L_WARN;
    snprintf(head, hn, "%s", tr("Readout off"));
    snprintf(line, ln, "%s", tr("Instant readout is off. Turn it on in VictronConnect."));
    return true;
  }
  if (d.rt == vble::REC_AC_CHARGER && d.age >= LIVE_MS) {
    // a shore power charger's Bluetooth is off without shore power: nothing wrong
    lv = L_INFO;
    snprintf(head, hn, "%s", tr("No shore power"));
    snprintf(line, ln, "%s", tr("Its Bluetooth is off without shore power, or it is out of reach."));
    return true;
  }
  if (d.age == NEVER || !d.dec) {  // (main gives values exactly when it gives an age)
    lv = L_BAD;
    snprintf(head, hn, "%s", tr("Not heard"));
    if (d.heard == NEVER) snprintf(line, ln, "%s", tr("Not heard since start. Is Bluetooth on, and the screen close enough?"));
    else snprintf(line, ln, "%s", tr("Heard, but no values yet."));
    return true;
  }
  if (d.age >= LIVE_MS) {
    lv = L_BAD;
    snprintf(head, hn, "%s", tr("Not heard"));
    agoText(ago, sizeof(ago), d.age);
    snprintf(line, ln, tr("Last heard %s ago."), ago);
    return true;
  }
  return false;
}

BatState battery(const Dev& d, uint32_t) {
  BatState b{};
  b.level = L_OK;
  if (silent(d, b.level, b.head, sizeof(b.head), b.line, sizeof(b.line))) return b;

  double e;
  if (get(d, "/ErrorCode", e) && e != 0) {
    b.level = L_BAD;
    snprintf(b.head, sizeof(b.head), "%s", tr("Fault"));
    bmsError(b.line, sizeof(b.line), (int)e);
    return b;
  }
  // VictronConnect's codes W-Bnn / A-Bnn are the fields in this order
  const char* const A[] = {tr("Low cell voltage"), tr("High current"), tr("High BMS temperature"), tr("Contactor fault"),
                                  tr("Lost contact with the cells"), tr("Load disconnect"), tr("Low SoC"),
                                  tr("Low bank voltage"), tr("High battery temperature")};
  char alarms[128] = "", warnings[128] = "", t[64];
  for (int k = 0; k < 9; k++) {
    int v = bms2(d, 72 + 2 * k);
    if (v < 2) continue;
    const char* txt = A[k];
    if (k == 5 && v == 3) txt = tr("Load disconnected");
    if (k == 5 && v == 2) txt = tr("Load will disconnect");
    snprintf(t, sizeof(t), "%s-B%02d %s", v == 3 ? "A" : "W", k + 1, txt);
    append(v == 3 ? alarms : warnings, sizeof(alarms), t);
  }
  if (*alarms) {
    b.level = L_BAD;
    snprintf(b.head, sizeof(b.head), "%s", tr("Alarm"));
    snprintf(b.line, sizeof(b.line), "%s", alarms);
    return b;
  }
  if (*warnings) {
    b.level = L_WARN;
    snprintf(b.head, sizeof(b.head), "%s", tr("Warning"));
    snprintf(b.line, sizeof(b.line), "%s", warnings);
    return b;
  }
  if (bms2(d, 60) >= 2) {
    b.level = L_WARN;
    snprintf(b.head, sizeof(b.head), "%s", tr("Discharge off"));
    snprintf(b.line, sizeof(b.line), "%s", tr("The battery does not allow discharging right now."));
    return b;
  }

  double soc, v, a, tc;
  bool hs = get(d, "/Soc", soc), hv = get(d, "/Dc/0/Voltage", v), ha = get(d, "/Dc/0/Current", a),
       ht = get(d, "/Dc/0/Temperature", tc);
  char s1[16], s2[16], s3[16], s4[16];
  fmt(s1, sizeof(s1), hs, soc, 0, "%");
  fmt(s2, sizeof(s2), hv, v, 2, "V");
  fmt(s3, sizeof(s3), ha, a, 1, "A");
  fmt(s4, sizeof(s4), ht, tc, 0, "°C");
  snprintf(b.line, sizeof(b.line), "%s · %s · %s · %s", s1, s2, s3, s4);
  if (bms2(d, 58) >= 2) {
    b.level = L_INFO;
    snprintf(b.head, sizeof(b.head), "%s", tr("Charge off"));
    return b;
  }
  snprintf(b.head, sizeof(b.head), "OK");
  return b;
}

Motor motor(const Dev* d, int n) {
  Motor m;
  int engineOffUnits = 0;
  const char* states[4] = {};
  int ns = 0;
  const Dev* firstLive = nullptr;
  for (int i = 0; i < n; i++) {
    const Dev& x = d[i];
    if (!engineCharger(x)) continue;
    m.units++;
    char t[96];
    if (!live(x)) {
      Level lv;
      char head[32], line[96];
      silent(x, lv, head, sizeof(head), line, sizeof(line));
      snprintf(t, sizeof(t), "%s: %s", x.name, head);
      append(m.problem, sizeof(m.problem), t);
      if (m.level < L_WARN) m.level = L_WARN;
      continue;
    }
    m.liveUnits++;
    if (!firstLive) firstLive = &x;
    double st = 0, err = 0, off = 0, v;
    bool hasSt = get(x, "/State", st);
    if (get(x, "/Dc/0/Current", v)) {
      m.amps += v;
      m.hasA = true;
      if (m.unitN < 4) m.unitAmps[m.unitN++] = v;
    }
    if (get(x, "/Dc/0/Power", v)) { m.watts += v; m.hasW = true; }
    if (get(x, "/Dc/In/V", v)) {
      if (!m.hasIn || v > m.inV) m.inV = v;
      m.hasIn = true;
    }
    get(x, "/DeviceOffReason", off);
    if (get(x, "/ErrorCode", err) && err != 0) {
      char e[80];
      chargerError(e, sizeof(e), (int)err);
      snprintf(t, sizeof(t), "%s: %s", x.name, e);
      append(m.problem, sizeof(m.problem), t);
      m.level = L_BAD;
    }
    int s = hasSt ? (int)st : -1;
    if (s >= 0 && charging(s)) {
      m.charging = true;
      if (x.rt == vble::REC_DCDC) m.blindCharging = true;
      const char* name = stateText(s);
      bool dup = false;
      for (int k = 0; k < ns; k++) dup |= !strcmp(states[k], name);
      if (!dup && ns < 4) states[ns++] = name;
    } else if ((uint32_t)off & (0x80 | 0x01)) {
      engineOffUnits++;
    }
  }
  if (m.charging) {
    for (int k = 0; k < ns; k++) append(m.state, sizeof(m.state), states[k]);
    // "·" from append reads oddly between states: use a slash
    for (char* p = strstr(m.state, " · "); p; p = strstr(p, " · ")) memcpy(p, " / ", 3), memmove(p + 3, p + 4, strlen(p + 4) + 1);
  } else if (m.liveUnits && engineOffUnits == m.liveUnits) {
    m.engineOff = true;
    snprintf(m.state, sizeof(m.state), "%s", tr("Engine off"));
  } else if (firstLive) {
    double st = 0, off = 0;
    get(*firstLive, "/State", st);
    get(*firstLive, "/DeviceOffReason", off);
    char r[64];
    offReason(r, sizeof(r), (uint32_t)off);
    snprintf(m.state, sizeof(m.state), "%s", *r ? r : stateText((int)st));
  }
  return m;
}

Solar solar(const Dev* d, int n) {
  Solar o;
  const char* states[4] = {};
  int ns = 0;
  for (int i = 0; i < n; i++) {
    const Dev& x = d[i];
    if (x.rt != vble::REC_SOLAR) continue;
    o.units++;
    char t[96];
    if (!live(x)) {
      Level lv;
      char head[32], line[96];
      silent(x, lv, head, sizeof(head), line, sizeof(line));
      snprintf(t, sizeof(t), "%s: %s", x.name, head);
      append(o.problem, sizeof(o.problem), t);
      if (o.level < L_WARN) o.level = L_WARN;
      continue;
    }
    o.liveUnits++;
    double v, st = 0, err = 0;
    if (get(x, "/Yield/Power", v)) o.watts += v, o.hasW = true;
    if (get(x, "/History/Daily/0/Yield", v)) o.yieldKWh += v, o.hasYield = true;
    if (get(x, "/Dc/0/Current", v)) o.amps += v, o.hasA = true;
    if (get(x, "/ErrorCode", err) && err != 0) {
      char e[80];
      chargerError(e, sizeof(e), (int)err);
      snprintf(t, sizeof(t), "%s: %s", x.name, e);
      append(o.problem, sizeof(o.problem), t);
      o.level = L_BAD;
    }
    if (get(x, "/State", st)) {
      if (charging((int)st)) o.charging = true;
      const char* name = stateText((int)st);
      bool dup = false;
      for (int k = 0; k < ns; k++) dup |= !strcmp(states[k], name);
      if (!dup && ns < 4) states[ns++] = name;
    }
  }
  for (int k = 0; k < ns; k++) {  // "Bulk / Absorption", like the Orion XS
    size_t l = strlen(o.state);
    snprintf(o.state + l, sizeof(o.state) - l, "%s%s", k ? " / " : "", states[k]);
  }
  return o;
}

Shore shore(const Dev* d, int n) {
  Shore o;
  const char* states[4] = {};
  int ns = 0;
  for (int i = 0; i < n; i++) {
    const Dev& x = d[i];
    if (!shoreCharger(x)) continue;
    o.units++;
    char t[96];
    if (!live(x)) {
      Level lv;
      char head[32], line[96];
      silent(x, lv, head, sizeof(head), line, sizeof(line));
      if (lv == L_INFO) {  // no shore power: its Bluetooth is off
        o.offUnits++;
        continue;
      }
      snprintf(t, sizeof(t), "%s: %s", x.name, head);
      append(o.problem, sizeof(o.problem), t);
      if (o.level < L_WARN) o.level = L_WARN;
      continue;
    }
    o.liveUnits++;
    double v, st = 0, err = 0;
    if (get(x, "/Dc/0/Current", v)) o.amps += v, o.hasA = true;  // the first output: the service battery
    if (get(x, "/Ac/In/L1/I", v)) o.acA += v, o.hasAc = true;
    if (get(x, "/ErrorCode", err) && err != 0) {
      char e[80];
      chargerError(e, sizeof(e), (int)err);
      snprintf(t, sizeof(t), "%s: %s", x.name, e);
      append(o.problem, sizeof(o.problem), t);
      o.level = L_BAD;
    }
    if (get(x, "/State", st)) {
      if (charging((int)st)) o.charging = true;
      const char* name = stateText((int)st);
      bool dup = false;
      for (int k = 0; k < ns; k++) dup |= !strcmp(states[k], name);
      if (!dup && ns < 4) states[ns++] = name;
    }
  }
  for (int k = 0; k < ns; k++) {
    size_t l = strlen(o.state);
    snprintf(o.state + l, sizeof(o.state) - l, "%s%s", k ? " / " : "", states[k]);
  }
  return o;
}

Charger charger(const Dev& d) {
  Charger c{};
  c.level = L_OK;
  if (silent(d, c.level, c.state, sizeof(c.state), c.note, sizeof(c.note))) return c;
  double st = 0, err = 0, off = 0, v0, a0, vin, ain, p, pv;
  bool hasSt = get(d, "/State", st);
  get(d, "/ErrorCode", err);
  get(d, "/DeviceOffReason", off);
  bool hv = get(d, "/Dc/0/Voltage", v0), ha = get(d, "/Dc/0/Current", a0), hvin = get(d, "/Dc/In/V", vin),
       hain = get(d, "/Dc/In/I", ain), hp = get(d, "/Dc/0/Power", p), hpv = get(d, "/Yield/Power", pv);
  snprintf(c.state, sizeof(c.state), "%s", hasSt ? stateText((int)st) : "–");
  int s = hasSt ? (int)st : -1;
  c.level = s >= 0 && charging(s) ? L_OK : L_INFO;
  char a[16], b[16], x[16], y[16], z[16];
  fmt(a, sizeof(a), hvin, vin, 2, "V");
  fmt(b, sizeof(b), hain, ain, 1, "A");
  fmt(x, sizeof(x), hv, v0, 2, "V");
  fmt(y, sizeof(y), ha, a0, 1, "A");
  if (d.rt == vble::REC_ORION_XS) {
    fmt(z, sizeof(z), hp, p, 0, "W");
    snprintf(c.values, sizeof(c.values), tr("In %s %s  →  Out %s %s · %s"), a, b, x, y, z);
  } else if (d.rt == vble::REC_DCDC) {  // Orion-Tr Smart measures no current
    snprintf(c.values, sizeof(c.values), tr("In %s  →  Out %s"), a, x);
  } else if (d.rt == vble::REC_SOLAR) {
    fmt(z, sizeof(z), hpv, pv, 0, "W");
    snprintf(c.values, sizeof(c.values), tr("Solar %s  →  %s %s"), z, x, y);
  } else {
    snprintf(c.values, sizeof(c.values), tr("Out %s %s"), x, y);
  }
  if (err != 0) {
    c.level = L_BAD;
    chargerError(c.note, sizeof(c.note), (int)err);
  } else if (s == 2) {
    c.level = L_BAD;
    snprintf(c.note, sizeof(c.note), "%s", tr("The charger reports a fault"));
  } else if (!(s >= 0 && charging(s)) && off) {
    offReason(c.note, sizeof(c.note), (uint32_t)off);
  }
  return c;
}

Shunt shunt(const Dev* d, int n) {
  Shunt s;
  for (int i = 0; i < n; i++) {
    const Dev& x = d[i];
    if (x.rt != vble::REC_BATTERY_MONITOR) continue;
    s.found = true;
    Level lv = L_OK;
    char head[32], line[96];
    if (silent(x, lv, head, sizeof(head), line, sizeof(line))) {
      s.level = lv;
      snprintf(s.note, sizeof(s.note), "%s: %s", x.name, head);
      return s;
    }
    double v;
    if (get(x, "/Soc", v)) { s.valid = true; s.soc = v; }
    if (get(x, "/Dc/0/Voltage", v)) { s.hasV = true; s.volts = v; }
    if (get(x, "/Dc/0/Current", v)) { s.hasA = true; s.amps = v; }
    if (get(x, "/TimeToGo", v)) { s.hasTtg = true; s.ttg = v; }
    if (get(x, "/ConsumedAmphours", v)) { s.hasAh = true; s.ah = v; }
    if (get(x, "/Dc/1/Voltage", v)) { s.hasStarter = true; s.starterV = v; }
    const struct { const char* p; const char* t; } AL[] = {
        {"/Alarms/LowSoc", tr("Alarm: low SoC")}, {"/Alarms/LowVoltage", tr("Alarm: low voltage")},
        {"/Alarms/HighVoltage", tr("Alarm: high voltage")}, {"/Alarms/LowTemperature", tr("Alarm: low temperature")},
        {"/Alarms/HighTemperature", tr("Alarm: high temperature")}};
    for (auto& a : AL)
      if (get(x, a.p, v) && v >= 2) {
        s.level = L_BAD;
        snprintf(s.note, sizeof(s.note), "%s", a.t);
        break;
      }
    return s;
  }
  return s;
}

Summary summary(const Dev& d) {
  Summary s{};
  s.level = L_OK;
  if (d.rt == vble::REC_BMS) {
    BatState b = battery(d);
    s.level = b.level;
    snprintf(s.head, sizeof(s.head), "%s", b.head);
    snprintf(s.line, sizeof(s.line), "%s", b.line);
    return s;
  }
  if (isCharger(d.rt)) {
    Charger c = charger(d);
    s.level = c.level == L_INFO ? L_OK : c.level;
    snprintf(s.head, sizeof(s.head), "%s", c.state);
    snprintf(s.line, sizeof(s.line), "%s", *c.note ? c.note : c.values);
    if (c.level == L_INFO && *c.note) s.level = L_INFO;
    return s;
  }
  if (silent(d, s.level, s.head, sizeof(s.head), s.line, sizeof(s.line))) return s;
  double soc = 0, v = 0, a = 0, ah = 0;
  bool hs = get(d, "/Soc", soc), hv = get(d, "/Dc/0/Voltage", v), ha = get(d, "/Dc/0/Current", a),
       hah = get(d, "/ConsumedAmphours", ah);
  char x[16], y[16], z[24];
  if (hs) fmt(s.head, sizeof(s.head), true, soc, 0, "%");
  else snprintf(s.head, sizeof(s.head), "%s", tr("OK"));
  fmt(x, sizeof(x), hv, v, 2, "V");
  fmt(y, sizeof(y), ha, a, 1, "A");
  if (hah) {
    fmt(z, sizeof(z), true, ah, 1, "Ah");
    snprintf(s.line, sizeof(s.line), "%s · %s · %s", x, y, z);
  } else {
    snprintf(s.line, sizeof(s.line), "%s · %s", x, y);
  }
  if (d.rt == vble::REC_INVERTER) {  // its state, and what it gives: DC in, AC out
    double st, acV = 0, va = 0;
    if (get(d, "/State", st)) {
      snprintf(s.head, sizeof(s.head), "%s", stateText((int)st));
      if ((int)st == 2) s.level = L_BAD;
    }
    bool hac = get(d, "/Ac/Out/L1/V", acV), hva = get(d, "/Ac/Out/L1/S", va);
    char p[16], q[16];
    fmt(p, sizeof(p), hac, acV, 0, "V AC");
    fmt(q, sizeof(q), hva, va, 0, "VA");
    snprintf(s.line, sizeof(s.line), "%s · %s · %s", x, p, q);
  } else if (d.rt == vble::REC_SMART_LITHIUM) {  // no state of charge: the cells, lowest and highest
    double t = 0, lo = 0, hi = 0;
    bool ht = get(d, "/Dc/0/Temperature", t), hl = get(d, "/System/MinCellVoltage", lo), hh = get(d, "/System/MaxCellVoltage", hi);
    char p[16], q[16], r[16];
    fmt(p, sizeof(p), ht, t, 0, "°C");
    fmt(q, sizeof(q), hl, lo, 2, "");
    fmt(r, sizeof(r), hh, hi, 2, "V");
    snprintf(s.line, sizeof(s.line), "%s · %s · %s–%s", x, p, q, r);
  }
  if (d.rt == vble::REC_BATTERY_MONITOR) {
    Shunt sh = shunt(&d, 1);
    if (sh.level >= L_WARN) {
      s.level = sh.level;
      snprintf(s.line, sizeof(s.line), "%s", sh.note);
    }
  } else {  // an inverter or a DC meter: the first alarm it sends, in red
    static const struct { const char* p; const char* t; } AL[] = {
        {"/Alarms/Overload", "Alarm: overload"}, {"/Alarms/LowVoltage", "Alarm: low voltage"},
        {"/Alarms/HighVoltage", "Alarm: high voltage"}, {"/Alarms/HighTemperature", "Alarm: high temperature"},
        {"/Alarms/LowTemperature", "Alarm: low temperature"}, {"/Alarms/Ripple", "Alarm: DC ripple"},
        {"/Alarms/LowVoltageAcOut", "Alarm: low AC voltage"}, {"/Alarms/HighVoltageAcOut", "Alarm: high AC voltage"}};
    double al;
    for (auto& a : AL)
      if (get(d, a.p, al) && al >= 1) {
        s.level = L_BAD;
        snprintf(s.head, sizeof(s.head), "%s", tr("Alarm"));
        snprintf(s.line, sizeof(s.line), "%s", tr(a.t));
        break;
      }
  }
  return s;
}

double TtgCalm::update(bool has, double ttgS, uint32_t ms, double tauS) {
  if (!has || !(ttgS > 0)) {
    if (on && !lostAt) lostAt = ms ? ms : 1;
    if (on && (uint32_t)(ms - lostAt) > 120000) on = false;
    return NAN;
  }
  if (!on || lostAt) at = ms;  // the time without a figure does not count
  lostAt = 0;
  if (!on) {
    on = true, rate = 1 / ttgS;
    return ttgS;
  }
  double dt = (uint32_t)(ms - at) / 1000.0;
  at = ms;
  rate += (1 / ttgS - rate) * (1 - exp(-dt / tauS));
  return 1 / rate;
}

double ttgRounded(double sec) {
  double step = sec < 3600 ? 60 : sec < 10 * 3600 ? 300 : sec < 48 * 3600 ? 900 : 3600;
  return round(sec / step) * step;
}

bool engineCharger(const Dev& d) {
  return (d.rt == vble::REC_ORION_XS || d.rt == vble::REC_DCDC) && d.charges == CH_SERVICE;
}

bool shoreCharger(const Dev& d) { return d.rt == vble::REC_AC_CHARGER && d.charges == CH_SERVICE; }

}  // namespace scr
