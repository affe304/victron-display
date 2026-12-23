#include "screen_draw.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "fonts.h"
#include "demo.h"

namespace screen {
namespace {

using lgfx::textdatum_t;
using scr::tr;

// Nordic and plain: a warm paper white, one blue, thin lines instead of boxes. Night: the same, dark.
struct Theme { uint32_t bg, line, ink, dim, acc, accInk, accSoft, ok, warn, bad, key, sun; };
constexpr Theme DAY{0xF4F2EDU, 0xD9D5CBU, 0x1B2328U, 0x6B747AU, 0x1D4F91U, 0xFFFFFFU, 0xE2E9F2U,
                    0x2F7D53U, 0xB26A00U, 0xC23B2EU, 0xE7E3DBU, 0xC99A1EU};
constexpr Theme NIGHT{0x0D1317U, 0x27323AU, 0xE6EBEEU, 0x8A969DU, 0x86ADDBU, 0x0D1317U, 0x1B2B3CU,
                      0x6FBF91U, 0xE2A65BU, 0xEE7B6FU, 0x1F2930U, 0xE6C35CU};
const Theme* th = &DAY;
#define BG (th->bg)
#define LINE (th->line)
#define INK (th->ink)
#define DIM (th->dim)
#define ACC (th->acc)
#define ACC_INK (th->accInk)
#define ACC_SOFT (th->accSoft)
#define OK (th->ok)
#define WARN (th->warn)
#define BAD (th->bad)
#define KEY (th->key)
#define SUN (th->sun)  // the solar graph

lgfx::PointerWrapper wS, wM, wL, wH;
lgfx::VLWfont fS, fM, fL, fH;

// ------------------------------------------------------------- buttons ----
// Every page registers its buttons while it is drawn; press() looks them up.
enum Act : uint8_t {
  A_TAB, A_SAY, A_SETTINGS, A_WIFI, A_N2K, A_LANG, A_DIM, A_BRIGHT, A_FLIP, A_THEME, A_VOICE, A_VOL_DN, A_VOL_UP,
  A_SLEEP_DN, A_SLEEP_UP, A_IDLE_DN, A_IDLE_UP, A_ALARM_DN, A_ALARM_UP, A_HIST_Q, A_HIST_RANGE, A_SOLAR_GRAPH, A_DEMO, A_WIFI_OPEN, A_WIFI_MODE, A_NETS, A_NET, A_SCAN, A_KB,
  A_KBDEL, A_KBSHIFT, A_KBSYM, A_KBOK, A_UPD_CHECK, A_UPD_INSTALL, A_BACK, A_ADD, A_DEV, A_NEAR, A_KEYCH, A_KEYDEL, A_KEYOK, A_DELETE, A_UP, A_DOWN
};
struct Btn { int16_t x, y, w, h; Act act; int16_t arg; };
Btn btns[48];
int nb = 0;
void reg(int x, int y, int w, int h, Act a, int arg = 0) {
  if (nb < (int)(sizeof(btns) / sizeof(btns[0]))) btns[nb++] = {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, a, (int16_t)arg};
}

uint32_t levelColor(scr::Level l, uint32_t ok) {
  switch (l) {
    case scr::L_OK: return ok;
    case scr::L_INFO: return DIM;
    case scr::L_WARN: return WARN;
    default: return BAD;
  }
}
uint32_t levelColor(scr::Level l) { return levelColor(l, OK); }

// Shortens s with "…" until it is at most maxW pixels wide in the current font
void fit(lgfx::LovyanGFX& g, const char* s, int maxW, char* out, size_t n) {
  snprintf(out, n, "%s", s);
  if (maxW <= 0 || g.textWidth(out) <= maxW) return;
  size_t len = strlen(out);
  while (len > 0) {
    do len--; while (len > 0 && ((uint8_t)out[len] & 0xC0) == 0x80);  // whole UTF-8 characters
    while (len > 0 && out[len - 1] == ' ') len--;
    if (len + 4 > n) continue;
    memcpy(out + len, "…", 4);  // 3 bytes + the end
    if (g.textWidth(out) <= maxW) return;
  }
  out[0] = 0;
}

void text(lgfx::LovyanGFX& g, const lgfx::IFont* f, int x, int y, const char* s, uint32_t col, textdatum_t d,
          int maxW = 0) {
  g.setFont(f);
  g.setTextDatum(d);
  g.setTextColor(col);
  char buf[160];
  fit(g, s, maxW, buf, sizeof(buf));
  g.drawString(buf, x, y);
}

// A small label in capitals, as above a figure
int label(lgfx::LovyanGFX& g, int x, int y, const char* s, uint32_t col = 0xFFFFFFFFU,
          textdatum_t datum = textdatum_t::top_left) {
  char u[64];
  size_t k = 0;
  for (const char* p = s; *p && k < sizeof(u) - 3; p++) {
    unsigned char c = *p;
    if (c >= 'a' && c <= 'z') u[k++] = c - 32;
    else if (c == 0xC3 && (p[1] == '\xA5' || p[1] == '\xA4' || p[1] == '\xB6')) u[k++] = c, u[k++] = p[1] - 32, p++;  // å ä ö
    else u[k++] = c;
  }
  u[k] = 0;
  text(g, &fS, x, y, u, col == 0xFFFFFFFFU ? DIM : col, datum);
  return g.textWidth(u);
}

uint32_t mix(uint32_t a, uint32_t b, float t) {  // a to b, t 0..1
  auto ch = [&](int sh) { return (uint32_t)lroundf(((a >> sh) & 255) * (1 - t) + ((b >> sh) & 255) * t) << sh; };
  return ch(16) | ch(8) | ch(0);
}

int width(lgfx::LovyanGFX& g, const lgfx::IFont* f, const char* s) {
  g.setFont(f);
  return g.textWidth(s);
}

enum Style : uint8_t { B_SOFT, B_MAIN, B_QUIET, B_DANGER };
void button(lgfx::LovyanGFX& g, int x, int y, int w, int h, const char* lbl, Act a, int arg = 0, Style st = B_SOFT,
            const lgfx::IFont* f = nullptr, bool on = true) {
  uint32_t fill = st == B_MAIN ? ACC : st == B_QUIET ? BG : KEY, col = st == B_MAIN ? ACC_INK : INK;
  if (st == B_DANGER) fill = BG, col = BAD;
  if (!on) fill = BG, col = LINE;
  g.fillRoundRect(x, y, w, h, 10, fill);
  if (st == B_DANGER || st == B_QUIET || !on) g.drawRoundRect(x, y, w, h, 10, st == B_DANGER && on ? BAD : LINE);
  text(g, f ? f : &fM, x + w / 2, y + h / 2 + 1, lbl, col, textdatum_t::middle_center, w - 6);
  if (on) reg(x, y, w, h, a, arg);
}

// A big light figure with its unit after it, standing on baseline y. Narrowed to maxW with the
// unit if it is wider (100 %, 1240 W), so it never runs into the line in the middle.
void bigNumber(lgfx::LovyanGFX& g, int x, int y, const char* num, const char* unit, uint32_t col, int maxW = 206) {
  int wn = width(g, &fH, num), wu = width(g, &fL, unit);
  const lgfx::IFont* fu = &fL;
  if (wn + 4 + wu > maxW) fu = &fM, wu = width(g, &fM, unit);  // first a smaller unit, then a narrower figure
  float k = 1;
  if (wn + 4 + wu > maxW) k = (float)(maxW - 4 - wu) / wn, k = k < 0.6f ? 0.6f : k;
  g.setTextSize(k);
  text(g, &fH, x - 4, y, num, col, textdatum_t::baseline_left);
  g.setTextSize(1);
  text(g, fu, x + (int)(wn * k) + 4, y, unit, DIM, textdatum_t::baseline_left);
}

void hairline(lgfx::LovyanGFX& g, int y, int x0 = 20, int x1 = W - 20) { g.drawFastHLine(x0, y, x1 - x0, LINE); }

const char* typeName(uint8_t rt) {
  switch (rt) {
    case vble::REC_BATTERY_MONITOR: return tr("Battery monitor");
    case vble::REC_BMS: return tr("Battery");
    case vble::REC_ORION_XS: return "Orion XS";
    case vble::REC_DCDC: return tr("DC-DC charger");
    case vble::REC_SOLAR: return tr("Solar charger");
    case vble::REC_AC_CHARGER: return tr("Charger");
    case 0: return tr("Not heard yet");
  }
  return tr("Victron device");
}

void macText(char* out, size_t n, uint64_t m) {
  snprintf(out, n, "%02X:%02X:%02X:%02X:%02X:%02X", (unsigned)(m >> 40 & 255), (unsigned)(m >> 32 & 255),
           (unsigned)(m >> 24 & 255), (unsigned)(m >> 16 & 255), (unsigned)(m >> 8 & 255), (unsigned)(m & 255));
}

scr::Level worst(const scr::Dev* d, int n) {
  scr::Level w = scr::L_OK;
  for (int i = 0; i < n; i++) {
    scr::Level l = scr::summary(d[i]).level;
    if (l > w) w = l;
  }
  return w;
}

// ------------------------------------------------------------- overview ----

const int HOME_LX = 30, HOME_RX = 270, HOME_BASE = 162;
bool homePulse = false;  // the engine charges: "Engine charging" pulses
bool demoNow = false;    // the demo mode: no adding or deleting devices

// "Engine charging" and its dot, brightening and fading once every 1.6 s
void enginePulse(lgfx::LovyanGFX& g, uint32_t ms, bool on) {
  float t = on ? 0.5f - 0.5f * cosf((ms % 1600) * 6.2831853f / 1600) : 0;
  g.fillRect(HOME_RX - 2, 18, W - HOME_RX - 6, 26, BG);
  int lw = label(g, HOME_RX, 24, tr("Engine charging"), on ? mix(DIM, ACC, t) : DIM);
  if (on) g.fillCircle(HOME_RX + lw + 13, 32, 5, mix(ACC_SOFT, ACC, 0.25f + 0.75f * t));
}

// Charging, discharging or idle, from the bank's current. Idle while the current stays within
// ± the threshold; it takes 0.7 of the threshold to fall back to idle, so it does not flicker.
enum BatMode : uint8_t { BM_IDLE, BM_CHARGING, BM_DISCHARGING };
BatMode batMode = BM_IDLE;
BatMode batteryMode(double a, double thr) {
  const double back = thr * 0.7;
  if (a > thr) batMode = BM_CHARGING;
  else if (a < -thr) batMode = BM_DISCHARGING;
  else if ((batMode == BM_CHARGING && a < back) || (batMode == BM_DISCHARGING && a > -back)) batMode = BM_IDLE;
  return batMode;
}

// 820 Wh, 1,24 kWh
void energy(char* out, size_t n, double wh) {
  if (wh < 999.5) scr::fmt(out, n, true, wh, 0, "Wh");
  else scr::fmt(out, n, true, wh / 1000, wh < 99950 ? 2 : 0, "kWh");
}

// 45 min, 5 h 32 min, 3 d 4 h
void duration(char* out, size_t n, double sec) {
  long m = lround(sec / 60);
  if (m < 60) snprintf(out, n, "%ld min", m);
  else if (m < 48 * 60) snprintf(out, n, "%ld h %ld min", m / 60, m % 60);
  else snprintf(out, n, "%ld %s %ld h", m / 1440, tr("d"), m % 1440 / 60);
}

void home(lgfx::LovyanGFX& g, const Ui& ui, const scr::Dev* d, int n, const Info& in, uint32_t ms) {
  char t[96], u[64], v[64];
  const int lx = HOME_LX, rx = HOME_RX, base = HOME_BASE;
  const bool banner = in.socAlarm && !in.socAlarmAcked;  // the alarm's strip covers the bottom lines
  // left: the battery bank's state of charge from the SmartShunt; its voltage, current, whether it
  // charges, discharges or rests, and the time to go
  label(g, lx, 24, tr("Service battery"));
  scr::Shunt sh = scr::shunt(d, n);
  if (!sh.found) {
    text(g, &fM, lx, 110, tr("No SmartShunt"), DIM, textdatum_t::top_left);
    text(g, &fS, lx, 140, tr("Add it under Menu"), DIM, textdatum_t::top_left, 200);
  } else {
    if (sh.hasA) {
      BatMode bm = batteryMode(sh.amps, ui.idleTenths / 10.0);
      const char* word = bm == BM_CHARGING ? tr("Charging") : bm == BM_DISCHARGING ? tr("Discharging") : tr("Idle");
      label(g, lx, 46, word, bm == BM_CHARGING ? OK : bm == BM_DISCHARGING ? WARN : DIM);
    }
    if (sh.valid) snprintf(t, sizeof(t), "%ld", lround(sh.soc));
    else snprintf(t, sizeof(t), "–");
    bigNumber(g, lx, base, t, "%", !sh.valid ? DIM : in.socAlarm || sh.soc < 15 ? BAD : INK);
    const int bw = 180;
    g.fillRoundRect(lx, base + 16, bw, 6, 3, LINE);
    if (sh.valid) {
      int fw = (int)lround(bw * (sh.soc < 0 ? 0 : sh.soc > 100 ? 100 : sh.soc) / 100);
      if (fw > 0) g.fillRoundRect(lx, base + 16, fw < 6 ? 6 : fw, 6, 3, sh.soc < 20 ? BAD : sh.soc < 40 ? WARN : ACC);
    }
    if (sh.hasV || sh.hasA) {
      scr::fmt(u, sizeof(u), sh.hasV, sh.volts, 2, "V");
      scr::fmt(v, sizeof(v), sh.hasA, sh.amps, fabs(sh.amps) < 99.95 ? 1 : 0, "A");
      snprintf(t, sizeof(t), "%s · %s", u, v);
      text(g, &fM, lx, base + 32, t, INK, textdatum_t::top_left, 200);
    }
    if (sh.hasTtg && batMode == BM_DISCHARGING && !banner) {  // the SmartShunt only knows it while discharging
      duration(u, sizeof(u), scr::ttgRounded(in.ttgCalmOk ? in.ttgCalm : sh.ttg));
      snprintf(t, sizeof(t), tr("%s left"), u);
      text(g, &fM, lx, base + 58, t, INK, textdatum_t::top_left, 200);
    }
    if (banner) {
    } else if (in.socAlarm) {
      snprintf(t, sizeof(t), tr("Alarm: under %u %%"), (unsigned)ui.alarmSoc);
      text(g, &fS, lx, base + 86, t, BAD, textdatum_t::top_left, 200);
    } else if (*sh.note) {
      text(g, &fS, lx, base + 86, sh.note, levelColor(sh.level), textdatum_t::top_left, 200);
    }
    // tap the figure: read the status aloud, and silence the alarm
    if (ui.voice || in.socAlarm) reg(0, 0, 240, CH, A_SAY);
  }

  g.drawFastVLine(240, 26, CH - 52, LINE);

  // right: the Orion XS chargers together, charging while the engine runs
  scr::Motor m = scr::motor(d, n);
  homePulse = m.liveUnits && m.charging && !m.engineOff;
  enginePulse(g, ms, homePulse);
  if (!m.units) {
    text(g, &fM, rx, 110, tr("No Orion XS"), DIM, textdatum_t::top_left);
    text(g, &fS, rx, 140, tr("Add them under Menu"), DIM, textdatum_t::top_left, 190);
  } else if (!m.liveUnits) {
    bigNumber(g, rx, base, "–", "A", DIM, W - 14 - rx);
  } else if (m.engineOff) {
    const char* off = tr("Engine off");  // the big font if it fits, else the middle one
    if (width(g, &fL, off) <= 200) text(g, &fL, rx, 104, off, DIM, textdatum_t::top_left, 200);
    else text(g, &fM, rx, 112, off, DIM, textdatum_t::top_left, 200);
  } else {
    // the big figure is all the Orion XS together
    if (m.hasA) scr::fmt(t, sizeof(t), true, m.amps, fabs(m.amps) < 9.95 ? 1 : 0, "");
    else snprintf(t, sizeof(t), "–");
    bigNumber(g, rx, base, t, "A", m.charging ? INK : DIM, W - 14 - rx);
    scr::fmt(u, sizeof(u), m.hasW, m.watts, 0, "W");
    snprintf(t, sizeof(t), "%s · %s", u, *m.state ? m.state : "–");
    text(g, &fM, rx, base + 14, t, m.charging ? ACC : DIM, textdatum_t::top_left, 190);
  }
  if (*m.problem) {
    text(g, &fS, rx, base + 40, m.problem, levelColor(m.level), textdatum_t::top_left, 190);
  } else if (m.unitN > 1 && !m.engineOff) {
    // what each one gives, so the sum above is plain: "2 units: 21,3 + 20,7 A"
    t[0] = 0;
    for (int i = 0; i < m.unitN; i++) {
      scr::fmt(u, sizeof(u), true, m.unitAmps[i], fabs(m.unitAmps[i]) < 99.95 ? 1 : 0, "");
      if (i) strncat(t, " + ", sizeof(t) - strlen(t) - 1);
      strncat(t, u, sizeof(t) - strlen(t) - 1);
    }
    strncat(t, " A", sizeof(t) - strlen(t) - 1);
    snprintf(v, sizeof(v), tr("%d units: %s"), m.unitN, t);
    text(g, &fS, rx, base + 40, v, DIM, textdatum_t::top_left, 190);
  }
  // the starter battery: only when the SmartShunt's aux input measures it
  if (sh.hasStarter && !banner) {
    scr::fmt(u, sizeof(u), true, sh.starterV, 2, "V");
    int uw = width(g, &fM, u);
    text(g, &fS, rx, base + 63, tr("Starter battery"), DIM, textdatum_t::top_left, W - 16 - rx - uw - 8);
    text(g, &fM, W - 16, base + 58, u, INK, textdatum_t::top_right);
  }
  // the low state of charge alarm, until a tap silences it
  if (banner) {
    g.fillRoundRect(10, CH - 42, W - 20, 36, 10, BAD);
    snprintf(t, sizeof(t), tr("Battery under %u %% · tap to silence"), (unsigned)ui.alarmSoc);
    text(g, &fM, W / 2, CH - 23, t, 0xFFFFFFU, textdatum_t::middle_center, W - 44);
    reg(10, CH - 42, W - 20, 36, A_SAY);
  }
}

// ------------------------------------------------------------- history ----

hist::Series hs;  // what the history page draws; made again when something changed
struct HistKey { uint8_t q = 255, range = 255; int cols = 0; uint32_t count = 0, slot = 0; bool demo = false; } histKey;
const uint32_t RANGE_S[3] = {24 * 3600, 7 * 24 * 3600, 30 * 24 * 3600};

// A round step for the scale of a graph
float niceStep(float span) {
  float raw = span / 4, p = powf(10, floorf(log10f(raw > 0 ? raw : 1))), m = raw / p;
  return (m < 1.5f ? 1 : m < 3.5f ? 2 : m < 7.5f ? 5 : 10) * p;
}

// One quantity over 24 h, 7 or 30 days in the box x0..x1, y0..y1, with its scale at the left and the
// time under it. False when there is nothing saved yet. hs holds the figures for the line under it.
bool graph(lgfx::LovyanGFX& g, uint8_t q, uint8_t range, int x0, int x1, int y0, int y1, const Info& in) {
  static const char* const RN[3] = {"24 h", "7 d", "30 d"};
  char t[64], u[32];
  const int cols = x1 - x0;
  if (range > 2) range = 0;
  uint32_t rangeS = RANGE_S[range];
  // made again for another choice, a new record, or every 5 minutes as time goes by
  uint32_t slot = in.unixNow / hist::PERIOD_S;
  if (histKey.q != q || histKey.range != range || histKey.cols != cols || histKey.count != in.histCount ||
      histKey.slot != slot || histKey.demo != in.demo) {
    if (in.demo) demo::series((hist::Qty)q, rangeS, in.unixNow, cols, hs);
    else hist::series((hist::Qty)q, rangeS, in.unixNow, cols, hs);
    histKey = {q, range, cols, in.histCount, slot, in.demo};
  }
  if (!hs.any) return false;
  // the scale
  float lo, hi;
  if (q == hist::Q_SOC) lo = 0, hi = 100;
  else if (q == hist::Q_V) {
    lo = floorf(hs.min * 2 - 0.4f) / 2, hi = ceilf(hs.max * 2 + 0.4f) / 2;
  } else if (q == hist::Q_A) {
    lo = hs.min < 0 ? hs.min * 1.1f : 0, hi = hs.max > 0 ? hs.max * 1.1f : 0;
    if (hi - lo < 10) hi = lo + 10;
  } else {
    float least = q == hist::Q_PV ? 50 : 10;
    lo = 0, hi = hs.max > least * 0.9f ? hs.max * 1.1f : least;
  }
  float step = niceStep(hi - lo);
  if (y1 - y0 < 120) step = niceStep((hi - lo) / 2) * 1;  // a small graph: fewer lines
  if (y1 - y0 < 120 && (hi - lo) / step > 3) step *= 2;
  lo = floorf(lo / step) * step, hi = ceilf(hi / step) * step;
  auto Y = [&](float val) { return y1 - (int)lroundf((val - lo) / (hi - lo) * (y1 - y0)); };
  // when the engine charged: a pale green behind
  if (q != hist::Q_PV) {
    uint32_t charge = mix(BG, OK, 0.16f);
    for (int i = 0, last = -100; i < hs.cols; i++)
      if (hs.charging[i]) {
        for (int k = i - last <= 12 ? last + 1 : i; k <= i; k++) g.drawFastVLine(x0 + k, y0, y1 - y0, charge);
        last = i;
      }
  }
  // grid and scale
  for (float gv = lo; gv <= hi + step / 2; gv += step) {
    int y = Y(gv);
    g.drawFastHLine(x0, y, cols, fabsf(gv) < step / 100 && lo < 0 ? DIM : LINE);
    int dec = step < 1 ? 1 : 0;
    scr::fmt(u, sizeof(u), true, gv, dec, "");
    text(g, &fS, x0 - 6, y, u, DIM, textdatum_t::middle_right);
  }
  for (int k = 1; k < 4; k++) g.drawFastVLine(x0 + cols * k / 4, y0, y1 - y0, LINE);
  // the values: an area under the line, like VRM; gaps are left open
  uint32_t line = ACC, area = ACC_SOFT;
  if (q == hist::Q_ENG) line = OK, area = mix(BG, OK, 0.35f);
  if (q == hist::Q_PV) line = SUN, area = mix(BG, SUN, 0.35f);
  int base = q == hist::Q_A ? Y(0) : y1;
  uint32_t band = mix(BG, line, 0.22f);
  int px = -1, py = 0, px2 = -1, py2 = 0;
  float pv = 0;
  auto column = [&](int x, float val) {  // the area under one column
    int y = Y(val);
    uint32_t c = area;
    if (q == hist::Q_A) c = val >= 0 ? mix(BG, OK, 0.35f) : mix(BG, WARN, 0.35f);
    if (y < base) g.drawFastVLine(x, y, base - y, c);
    else if (y > base) g.drawFastVLine(x, base, y - base, c);
  };
  for (int i = 0; i < hs.cols; i++) {
    int x = x0 + i;
    if (hs.has[i]) {
      int y = Y(hs.avg[i]);
      if (q != hist::Q_SOC && hs.hi[i] > hs.lo[i])  // the lowest and highest second: no peak is lost
        g.drawFastVLine(x, Y(hs.hi[i]), Y(hs.lo[i]) - Y(hs.hi[i]) + 1, band);
      if (q != hist::Q_V) {
        // between two records the area goes on, straight from one to the next
        int from = px >= 0 && x - px <= 12 ? px + 1 : x;
        for (int k = from; k <= x; k++) column(k, k == x ? hs.avg[i] : pv + (hs.avg[i] - pv) * (k - px) / (x - px));
      }
      if (px >= 0 && x - px <= 12) g.drawLine(px, py, x, y, line);
      else g.drawPixel(x, y, line);
      px = x, py = y, pv = hs.avg[i];
    }
    if (q == hist::Q_V && hs.has2[i]) {  // the starter battery, thinner and grey
      int y = Y(hs.avg2[i]);
      if (px2 >= 0 && x - px2 <= 12) g.drawLine(px2, py2, x, y, DIM);
      px2 = x, py2 = y;
    }
  }
  g.drawRect(x0, y0, cols, y1 - y0 + 1, LINE);
  // the time: how long ago at the left, now at the right
  snprintf(t, sizeof(t), tr("%s ago"), RN[range]);
  text(g, &fS, x0, y1 + 4, t, DIM, textdatum_t::top_left);
  text(g, &fS, x1, y1 + 4, tr("now"), DIM, textdatum_t::top_right);
  return true;
}

void history(lgfx::LovyanGFX& g, const Ui& ui, const Info& in, bool sun) {
  char t[96], u[32], v[32];
  // what to show, and over how long: one row of buttons, Solar only while a solar charger is
  // added. Each as wide as its word needs, the rest shared out; the small font if the middle one
  // does not fit (Finnish, with Solar).
  static const char* const QN[hist::Q_COUNT] = {"SoC", "V", "A", "Engine", "Solar"};
  static const char* const RN[3] = {"24 h", "7 d", "30 d"};
  const int nq = sun ? 5 : 4, nb = nq + 3, gap = 6, group = 12, avail = W - 20 - (nb - 2) * gap - group;
  const char* lb[8];
  for (int i = 0; i < nb; i++) lb[i] = tr(i < nq ? QN[i] : RN[i - nq]);
  int bw[8], need = 0;
  const lgfx::IFont* f = &fM;
  for (int pass = 0; pass < 3; pass++) {
    f = pass ? &fS : &fM;
    need = 0;
    for (int i = 0; i < nb; i++) {
      bw[i] = width(g, f, lb[i]) + (pass == 0 ? 20 : pass == 1 ? 14 : 10);
      if (bw[i] < (pass == 2 ? 30 : 40)) bw[i] = pass == 2 ? 30 : 40;
      need += bw[i];
    }
    if (need <= avail) break;
  }
  int extra = avail > need ? (avail - need) / nb : 0;
  for (int i = 0, x = 10; i < nb; i++) {
    bool on = i < nq ? ui.histQ == i : ui.histRange == i - nq;
    if (i == nq) x = W - 10 - [&] { int r = 0; for (int k = nq; k < nb; k++) r += bw[k] + extra; return r + 2 * gap; }();
    button(g, x, 8, bw[i] + extra, 36, lb[i], i < nq ? A_HIST_Q : A_HIST_RANGE, i < nq ? i : i - nq,
           on ? B_MAIN : B_SOFT, f);
    x += bw[i] + extra + gap;
  }

  const int y1 = 214;
  if (!graph(g, ui.histQ, ui.histRange, 52, W - 14, 58, y1, in)) {
    text(g, &fM, W / 2, 120, tr("No history yet"), DIM, textdatum_t::middle_center);
    text(g, &fS, W / 2, 148, tr("A point is saved every 5 minutes."), DIM, textdatum_t::middle_center, W - 40);
    return;
  }
  // a line about the period
  switch (ui.histQ) {
    case hist::Q_SOC:
      scr::fmt(u, sizeof(u), true, hs.socMin, 0, "%");
      scr::fmt(v, sizeof(v), true, hs.socMax, 0, "%");
      snprintf(t, sizeof(t), tr("Lowest %s · highest %s"), u, v);
      break;
    case hist::Q_V:
      scr::fmt(u, sizeof(u), true, hs.min, 2, "V");
      scr::fmt(v, sizeof(v), true, hs.max, 2, "V");
      {
        bool start = false;  // the grey line only when the SmartShunt measured the starter battery
        for (int i = 0; i < hs.cols && !start; i++) start = hs.has2[i];
        snprintf(t, sizeof(t), start ? tr("%s to %s · grey: starter battery") : "%s – %s", u, v);
      }
      break;
    case hist::Q_A: {
      char p1[24], p2[24];
      scr::fmt(u, sizeof(u), true, hs.ahIn, 0, "Ah");
      scr::fmt(v, sizeof(v), true, hs.ahOut, 0, "Ah");
      scr::fmt(p1, sizeof(p1), true, hs.aPeakIn, 0, "A");
      scr::fmt(p2, sizeof(p2), true, -hs.aPeakOut, 0, "A");
      snprintf(t, sizeof(t), tr("Charged %s · used %s · peaks %s / %s"), u, v, p1, p2);
      break;
    }
    case hist::Q_PV:
      energy(u, sizeof(u), hs.pvWh);
      scr::fmt(v, sizeof(v), true, hs.pvPeak, 0, "W");
      snprintf(t, sizeof(t), tr("From the sun %s · peak %s"), u, v);
      break;
    default: {
      char p1[24];
      scr::fmt(u, sizeof(u), true, hs.engAh, 0, "Ah");
      scr::fmt(p1, sizeof(p1), true, hs.engPeak, 0, "A");
      uint32_t m = hs.engS / 60;
      if (m < 60) snprintf(v, sizeof(v), "%lu min", (unsigned long)m);
      else snprintf(v, sizeof(v), "%lu h %lu min", (unsigned long)(m / 60), (unsigned long)(m % 60));
      snprintf(t, sizeof(t), tr("From the engine %s in %s · peak %s"), u, v, p1);
      break;
    }
  }
  // the middle font if it fits, else the small one
  text(g, width(g, &fM, t) <= W - 30 ? &fM : &fS, W / 2, y1 + 26, t, INK, textdatum_t::top_center, W - 30);
}

// ------------------------------------------------------------- solar ----

// The solar chargers together: what they give now and today on the left, the last 24 hours on
// the right. A tap on the graph opens it on the history page.
void solarPage(lgfx::LovyanGFX& g, const scr::Dev* d, int n, const Info& in) {
  char t[96], u[32], v[32];
  const int lx = HOME_LX, base = HOME_BASE;
  scr::Solar so = scr::solar(d, n);
  label(g, lx, 24, tr("Solar"));
  if (!so.liveUnits) {
    bigNumber(g, lx, base, "–", "W", DIM);
  } else {
    if (*so.state) label(g, lx, 46, so.state, so.charging ? OK : DIM);
    if (so.hasW) scr::fmt(t, sizeof(t), true, so.watts, 0, "");
    else snprintf(t, sizeof(t), "–");
    bigNumber(g, lx, base, t, "W", so.hasW && so.watts >= 1 ? INK : DIM);
    if (so.hasA) {
      scr::fmt(u, sizeof(u), true, so.amps, 1, "A");
      snprintf(t, sizeof(t), tr("To battery %s"), u);
      text(g, width(g, &fM, t) <= 204 ? &fM : &fS, lx, base + 14, t, so.charging ? OK : DIM, textdatum_t::top_left, 204);
    }
    if (so.hasYield) {
      energy(u, sizeof(u), so.yieldKWh * 1000);
      snprintf(t, sizeof(t), tr("Today %s"), u);
      text(g, width(g, &fM, t) <= 204 ? &fM : &fS, lx, base + 40, t, INK, textdatum_t::top_left, 204);
    }
  }
  if (*so.problem) text(g, &fS, lx, base + 68, so.problem, levelColor(so.level), textdatum_t::top_left, 200);
  else if (so.units > 1) {
    snprintf(t, sizeof(t), tr("%d solar chargers"), so.units);
    text(g, &fS, lx, base + 68, t, DIM, textdatum_t::top_left, 200);
  }

  g.drawFastVLine(240, 26, CH - 52, LINE);

  // the last 24 hours from the history
  const int gx0 = 296, gx1 = W - 16, gy0 = 56, gy1 = 190;
  label(g, 262, 24, tr("Last 24 h"));
  if (graph(g, hist::Q_PV, 0, gx0, gx1, gy0, gy1, in)) {
    energy(u, sizeof(u), hs.pvWh);
    scr::fmt(v, sizeof(v), true, hs.pvPeak, 0, "W");
    snprintf(t, sizeof(t), tr("%s · peak %s"), u, v);
    text(g, &fS, (262 + gx1) / 2, gy1 + 26, t, INK, textdatum_t::top_center, gx1 - 262);
  } else {
    text(g, &fS, (262 + gx1) / 2, 110, tr("No history yet"), DIM, textdatum_t::middle_center, gx1 - 262);
  }
  reg(250, 40, W - 250, gy1 + 40 - 40, A_SOLAR_GRAPH);
}

// ------------------------------------------------------------- menu ----

void header(lgfx::LovyanGFX& g, const char* title, bool back = true) {
  int x = 22;
  if (back) {
    button(g, 10, 8, 112, 38, tr("‹ Back"), A_BACK, 0, B_QUIET);
    x = 138;
  }
  text(g, &fM, x, 27, title, INK, textdatum_t::middle_left, W - x - 20);
}

// − value + at x, w wide
void stepper(lgfx::LovyanGFX& g, int x, int y, int h, const char* value, Act dn, Act up, int w = 150) {
  const int bw = 42, mid = w - 2 * bw - 6;
  button(g, x, y, bw, h, "−", dn, 0, B_SOFT, &fL);
  const lgfx::IFont* f = width(g, &fM, value) <= mid ? &fM : &fS;
  text(g, f, x + w / 2, y + h / 2 + 1, value, INK, textdatum_t::middle_center, mid);
  button(g, x + w - bw, y, bw, h, "+", up, 0, B_SOFT, &fL);
}

// Up and down in the header, when the list does not fit
void listArrows(lgfx::LovyanGFX& g, const Ui& ui, int total, int rows, int x) {
  if (total <= rows) return;
  button(g, x, 8, 44, 38, "↑", A_UP, 0, B_SOFT, &fM, ui.scroll > 0);
  button(g, x + 48, 8, 44, 38, "↓", A_DOWN, 0, B_SOFT, &fM, ui.scroll + rows < total);
}

void dot(lgfx::LovyanGFX& g, int x, int y, scr::Level l) {
  if (l >= scr::L_WARN) g.fillCircle(x, y, 4, levelColor(l));
}

// Every device with its state and values, like the Cerbo's device list
void menuList(lgfx::LovyanGFX& g, const Ui& ui, const scr::Dev* d, int n) {
  const int bs = 156, ba = 128, xs = W - 10 - bs, xa = xs - 8 - ba;
  button(g, xs, 8, bs, 38, tr("Settings"), A_SETTINGS);
  button(g, xa, 8, ba, 38, tr("+ Add"), A_ADD, 0, B_MAIN, nullptr, !demoNow);
  const int top = 54, rowH = 53, rows = (CH - top) / rowH;
  listArrows(g, ui, n, rows, xa - 8 - 92);
  if (n <= rows) text(g, &fM, 22, 27, tr("Devices"), INK, textdatum_t::middle_left, xa - 40);
  hairline(g, top);
  if (!n) {
    text(g, &fM, W / 2, 130, tr("No devices yet"), DIM, textdatum_t::middle_center);
    text(g, &fS, W / 2, 158, tr("Tap + Add"), DIM, textdatum_t::middle_center, W - 40);
  }
  for (int r = 0; r < rows && ui.scroll + r < n; r++) {
    int i = ui.scroll + r, y = top + r * rowH;
    scr::Summary s = scr::summary(d[i]);
    dot(g, 26, y + 17, s.level);
    int hw = width(g, &fM, s.head);
    text(g, &fM, 38, y + 7, d[i].name, INK, textdatum_t::top_left, W - 58 - hw - 24);
    text(g, &fM, W - 22, y + 7, s.head, levelColor(s.level, INK), textdatum_t::top_right);
    text(g, &fS, 38, y + 31, s.line, s.level >= scr::L_WARN ? levelColor(s.level) : DIM, textdatum_t::top_left,
         W - 60);
    hairline(g, y + rowH);
    reg(0, y, W, rowH, A_DEV, i);
  }
  if (*ui.msg) {
    g.fillRoundRect(40, CH - 48, W - 80, 40, 10, INK);
    text(g, &fS, W / 2, CH - 28, ui.msg, BG, textdatum_t::middle_center, W - 100);
  }
}

void menuDevice(lgfx::LovyanGFX& g, Ui& ui, const scr::Dev* d, int n) {
  if (ui.sel < 0 || ui.sel >= n) {
    ui.view = V_LIST;
    return;
  }
  const scr::Dev& x = d[ui.sel];
  header(g, x.name);
  hairline(g, 54);
  char t[96];
  scr::Summary s = scr::summary(x);
  int y = 54;
  const int rh = x.rt == vble::REC_BATTERY_MONITOR ? 34 : 38;
  auto line = [&](const char* k, const char* v, uint32_t c) {
    text(g, &fS, 22, y + rh / 2 - 8, k, DIM, textdatum_t::top_left);
    text(g, &fM, 160, y + rh / 2 - 10, v, c, textdatum_t::top_left, W - 180);
    y += rh;
    hairline(g, y);
  };
  line(tr("Type"), typeName(x.rt), INK);
  line(tr("State"), s.head, levelColor(s.level, INK));
  bool shuntPage = x.rt == vble::REC_BATTERY_MONITOR;
  if (shuntPage) {  // one row less: room for its two settings
    char ago[32];
    uint32_t sec = x.heard / 1000;
    if (x.heard == scr::NEVER) snprintf(ago, sizeof(ago), "%s", tr("Not since start"));
    else if (sec < 90) snprintf(ago, sizeof(ago), tr("%u s ago"), (unsigned)sec);
    else snprintf(ago, sizeof(ago), tr("%u min ago"), (unsigned)((sec + 30) / 60));
    if (x.heard == scr::NEVER) snprintf(t, sizeof(t), "%s", ago);
    else snprintf(t, sizeof(t), "%d dBm · %s", x.rssi, ago);
    line(tr("Last heard"), t, x.heard == scr::NEVER ? WARN : INK);
  } else if (x.heard != scr::NEVER) {
    snprintf(t, sizeof(t), "%d dBm", x.rssi);
    line(tr("Signal"), t, x.rssi < -88 ? WARN : INK);
    uint32_t sec = x.heard / 1000;
    if (sec < 90) snprintf(t, sizeof(t), tr("%u s ago"), (unsigned)sec);
    else snprintf(t, sizeof(t), tr("%u min ago"), (unsigned)((sec + 30) / 60));
    line(tr("Last heard"), t, INK);
  } else {
    line(tr("Last heard"), tr("Not since start"), WARN);
  }
  text(g, &fS, 22, y + 12, s.line, s.level >= scr::L_WARN ? levelColor(s.level) : DIM, textdatum_t::top_left,
       W - 44);
  if (shuntPage) {
    y += 30;
    hairline(g, y);
    // the overview says the battery is idle while the current, either way, is below this
    text(g, &fM, 22, y + 19, tr("Idle below"), INK, textdatum_t::middle_left, 200);
    scr::fmt(t, sizeof(t), true, ui.idleTenths / 10.0, 1, "A");
    stepper(g, 230, y + 3, 32, t, A_IDLE_DN, A_IDLE_UP, 186);
    y += 38;
    hairline(g, y);
    // a beep and the voice under this state of charge
    text(g, &fM, 22, y + 19, tr("Alarm below"), INK, textdatum_t::middle_left, 200);
    if (ui.alarmSoc) snprintf(t, sizeof(t), "%u %%", (unsigned)ui.alarmSoc);
    else snprintf(t, sizeof(t), "%s", tr("Off"));
    stepper(g, 230, y + 3, 32, t, A_ALARM_DN, A_ALARM_UP, 186);
  }
  if (demoNow) return;  // a made-up device cannot be deleted
  g.fillRect(W - 10 - 190, 0, 200, 52, BG);  // Delete in the header, over the end of a long name
  button(g, W - 10 - 186, 8, 186, 38, tr(ui.armed ? "Tap again to delete" : "Delete"), A_DELETE, 0,
         ui.armed ? B_MAIN : B_DANGER);
}

void menuSettings(lgfx::LovyanGFX& g, const Ui& ui, const Info& in) {
  char t[96], v[32];
  header(g, tr("Settings"));
  // the demo mode: made-up devices and history, to show the display without a boat
  const char* dl = tr(in.demo ? "End demo" : "Demo");
  int dw = width(g, &fM, dl) + 28;
  g.fillRect(W - 14 - dw, 0, dw + 14, 52, BG);
  button(g, W - 10 - dw, 8, dw, 38, dl, A_DEMO, 0, in.demo ? B_MAIN : B_SOFT);
  hairline(g, 54);
  // WiFi: everything about it is in its own menu
  int y = 54;
  text(g, &fM, 22, y + 22, "WiFi", INK, textdatum_t::middle_left);
  if (in.wifiMode == 1) snprintf(v, sizeof(v), tr("On · %u min"), (unsigned)in.wifiMinutes);
  else snprintf(v, sizeof(v), "%s", tr(in.wifiMode == 2 ? "Always on" : "Off"));
  if (in.staOk) snprintf(t, sizeof(t), "%s · %s  ›", v, in.staSsid);
  else snprintf(t, sizeof(t), "%s  ›", v);
  text(g, &fM, W - 22, y + 22, t, in.wifiMode ? ACC : DIM, textdatum_t::middle_right, W - 130);
  reg(0, y, W, 44, A_WIFI_OPEN);
  y += 44;
  hairline(g, y);
  // NMEA 2000 and language, side by side
  text(g, &fM, 22, y + 21, "NMEA 2000", INK, textdatum_t::middle_left);
  text(g, &fM, 226, y + 21, tr(in.n2kOn ? "On" : "Off"), in.n2kOn ? (in.n2kHeard ? ACC : WARN) : DIM,
       textdatum_t::middle_right);
  reg(0, y, 240, 42, A_N2K);
  g.drawFastVLine(240, y + 8, 26, LINE);
  text(g, &fM, 258, y + 21, tr("Language"), INK, textdatum_t::middle_left);
  text(g, &fM, W - 22, y + 21, scr::langName(scr::lang), ACC, textdatum_t::middle_right);
  reg(240, y, 240, 42, A_LANG);
  y += 42;
  // three rows alike: a name, − value +, and a button on the right
  const int sx = 146, sw = 186, bx = 344, bw = W - 20 - bx, rh = 42, bh = 34;
  auto row = [&](const char* name) {
    hairline(g, y);
    text(g, &fM, 22, y + rh / 2, name, INK, textdatum_t::middle_left, sx - 30);
  };
  // light: brightness, and day or night colours
  row(tr("Light"));
  snprintf(t, sizeof(t), "%u %%", ui.bright);
  stepper(g, sx, y + 4, bh, t, A_DIM, A_BRIGHT, sw);
  button(g, bx, y + 4, bw, bh, tr(ui.night ? "Night" : "Day"), A_THEME, 0, ui.night ? B_MAIN : B_SOFT);
  y += rh;
  // the screen goes dark when nobody touches it; and turning the picture
  row(tr("Screen off"));
  if (ui.sleepMin) snprintf(t, sizeof(t), tr("After %u min"), (unsigned)ui.sleepMin);
  else snprintf(t, sizeof(t), "%s", tr("Never"));
  stepper(g, sx, y + 4, bh, t, A_SLEEP_DN, A_SLEEP_UP, sw);
  button(g, bx, y + 4, bw, bh, tr("Rotate"), A_FLIP);
  y += rh;
  // the voice: how loud, and on or off
  row(tr("Voice"));
  snprintf(t, sizeof(t), "%u %%", ui.volume);
  stepper(g, sx, y + 4, bh, t, A_VOL_DN, A_VOL_UP, sw);
  if (!in.voiceOk)
    text(g, &fM, bx + bw / 2, y + rh / 2, tr("No sound"), DIM, textdatum_t::middle_center, bw);
  else
    button(g, bx, y + 4, bw, bh, tr(ui.voice ? "On" : "Off"), A_VOICE, 0, ui.voice ? B_MAIN : B_SOFT);
  if (*ui.msg) {  // e.g. "Restarting …"
    g.fillRoundRect(60, 96, W - 120, 60, 12, INK);
    text(g, &fM, W / 2, 126, ui.msg, BG, textdatum_t::middle_center, W - 140);
  }
}

// WiFi: on or off, the network for internet, our own network, and updates from GitHub
void menuWifi(lgfx::LovyanGFX& g, const Ui& ui, const Info& in) {
  char t[128], v[48];
  header(g, "WiFi");
  hairline(g, 54);
  int y = 54;
  // off, on for a while, always
  const int sw = (W - 40 - 16) / 3;
  if (in.wifiMode == 1) snprintf(v, sizeof(v), tr("On · %u min"), (unsigned)in.wifiMinutes);
  else snprintf(v, sizeof(v), "%s", tr("On 30 min"));
  button(g, 20, y + 6, sw, 34, tr("Off"), A_WIFI_MODE, 0, in.wifiMode == 0 ? B_MAIN : B_SOFT);
  button(g, 20 + sw + 8, y + 6, sw, 34, v, A_WIFI_MODE, 1, in.wifiMode == 1 ? B_MAIN : B_SOFT);
  button(g, 20 + 2 * (sw + 8), y + 6, sw, 34, tr("Always on"), A_WIFI_MODE, 2, in.wifiMode == 2 ? B_MAIN : B_SOFT);
  y += 46;
  hairline(g, y);
  // the network for internet (a marina's or home WiFi)
  const int cb = 128;
  text(g, &fM, 22, y + 7, "Internet", INK, textdatum_t::top_left);
  uint32_t col = DIM;
  if (!in.staWanted) snprintf(t, sizeof(t), "%s", tr("No network chosen"));
  else if (in.staOk) snprintf(t, sizeof(t), tr("%s · connected · %s"), in.staSsid, in.ip), col = OK;
  else if (!in.wifiMode) snprintf(t, sizeof(t), tr("%s · WiFi is off"), in.staSsid);
  else snprintf(t, sizeof(t), "%s · %s", in.staSsid, tr("Connecting …")), col = WARN;
  text(g, &fS, 22, y + 33, t, col, textdatum_t::top_left, W - 44 - cb - 10);
  button(g, W - 20 - cb, y + 10, cb, 34, tr("Choose"), A_NETS);
  y += 54;
  hairline(g, y);
  // our own network, for a phone
  text(g, &fM, 22, y + 5, tr("Own network"), INK, textdatum_t::top_left);
  if (in.apOn) snprintf(t, sizeof(t), tr("%s · password %s · 192.168.4.1"), in.apSsid, in.apPass);
  else snprintf(t, sizeof(t), "%s", tr("Off now. On while WiFi is on for 30 min."));
  text(g, &fS, 22, y + 29, t, in.apOn ? ACC : DIM, textdatum_t::top_left, W - 44);
  y += 52;
  hairline(g, y);
  // updates from GitHub
  snprintf(t, sizeof(t), tr("Version %s"), in.fw);
  text(g, &fM, 22, y + 7, t, INK, textdatum_t::top_left);
  col = DIM;
  if (*in.updErr) snprintf(t, sizeof(t), "%s", tr(in.updErr)), col = BAD;
  else if (*in.latest && in.newer) snprintf(t, sizeof(t), tr("Version %s is available"), in.latest), col = ACC;
  else if (*in.latest) snprintf(t, sizeof(t), "%s", tr("Up to date")), col = OK;
  else if (!in.staWanted) snprintf(t, sizeof(t), "%s", tr("Choose a network with internet first."));
  else if (in.inet == 0) snprintf(t, sizeof(t), "%s", tr("No internet")), col = WARN;
  else snprintf(t, sizeof(t), "%s", tr("Not checked yet"));
  text(g, &fS, 22, y + 33, t, col, textdatum_t::top_left, W - 44 - cb - 10);
  if (*in.latest && in.newer) {
    snprintf(v, sizeof(v), tr("Install %s"), in.latest);
    button(g, W - 20 - cb, y + 10, cb, 34, v, A_UPD_INSTALL, 0, B_MAIN);
  } else {
    button(g, W - 20 - cb, y + 10, cb, 34, tr("Check"), A_UPD_CHECK, 0, B_SOFT, nullptr, in.staWanted);
  }
  if (*ui.msg) {  // e.g. "Restarting …" or an error
    g.fillRoundRect(40, 96, W - 80, 76, 12, INK);
    text(g, &fM, W / 2, 134, ui.msg, BG, textdatum_t::middle_center, W - 100);
  }
}

// four bars for the signal
void bars(lgfx::LovyanGFX& g, int x, int y, int rssi) {
  int n = rssi >= -55 ? 4 : rssi >= -65 ? 3 : rssi >= -75 ? 2 : 1;
  for (int i = 0; i < 4; i++) g.fillRect(x + i * 7, y - 5 - i * 4, 5, 5 + i * 4, i < n ? ACC : LINE);
}

// The networks a search found, strongest first
void menuNets(lgfx::LovyanGFX& g, const Ui& ui, const Info& in) {
  const int top = 54, rowH = 52, rows = (CH - top) / rowH, sb = 118;
  button(g, 10, 8, 112, 38, tr("‹ Back"), A_BACK, 0, B_QUIET);
  button(g, W - 10 - sb, 8, sb, 38, tr(in.scanning ? "Searching …" : "Search"), A_SCAN, 0, B_SOFT, nullptr,
         !in.scanning);
  int xa = W - 10 - sb - 8 - 92;
  listArrows(g, ui, in.netsN, rows, xa);
  text(g, &fM, 138, 27, tr("Networks"), INK, textdatum_t::middle_left, (in.netsN > rows ? xa : W - 10 - sb) - 148);
  hairline(g, top);
  if (!in.netsN)
    text(g, &fM, W / 2, 140, tr(in.scanning ? "Searching …" : "No networks found"), DIM, textdatum_t::middle_center);
  for (int r = 0; r < rows && ui.scroll + r < in.netsN; r++) {
    int i = ui.scroll + r, y = top + r * rowH;
    const WifiNet& x = in.nets[i];
    bool cur = in.staWanted && !strcmp(x.ssid, in.staSsid);
    text(g, &fM, 22, y + 7, x.ssid, INK, textdatum_t::top_left, W - 120);
    const char* sub = cur ? (in.staOk ? tr("Connected") : tr("Chosen")) : x.open ? tr("Open, no password") : tr("Password");
    text(g, &fS, 22, y + 31, sub, cur ? ACC : DIM, textdatum_t::top_left, W - 120);
    bars(g, W - 52, y + 34, x.rssi);
    hairline(g, y + rowH);
    reg(0, y, W, rowH, A_NET, i);
  }
}

// The password, typed on the screen
void menuPass(lgfx::LovyanGFX& g, const Ui& ui) {
  char t[96];
  snprintf(t, sizeof(t), tr("Password for %s"), ui.ssid);
  header(g, t);
  size_t len = strlen(ui.pass);
  if (*ui.msg) text(g, &fS, 22, 75, ui.msg, levelColor(ui.msgLevel), textdatum_t::middle_left, W - 44);
  else if (!len) text(g, &fS, 22, 75, tr("8-63 characters, or none for an open network"), DIM, textdatum_t::middle_left, W - 44);
  else {
    snprintf(t, sizeof(t), "%s_", ui.pass);  // shown as typed: nobody else is looking at the screen
    text(g, &fM, 22, 75, t, INK, textdatum_t::middle_left, W - 44);
  }
  static const char* const ROWS[4][3] = {
      {"qwertyuiop", "asdfghjkl", "zxcvbnm.-"},
      {"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM.-"},
      {"1234567890", "@#$%&*()'", "_=+/:;!?,"},
      {"1234567890", "\"<>[]{}\\|", "^`~.-_:;,"},
  };
  const int kw = 44, kh = 39, gap = 3, x0 = 6, y0 = 98;
  const char* const* rs = ROWS[ui.kb < 4 ? ui.kb : 0];
  for (int r = 0; r < 3; r++) {
    int y = y0 + r * (kh + gap), x = x0;
    if (r == 2) {  // shift first on the third row
      button(g, x, y, kw, kh, "↑", A_KBSHIFT, 0, ui.kb == 1 || ui.kb == 3 ? B_MAIN : B_SOFT, &fM);
      x += kw + gap;
    }
    for (const char* p = rs[r]; *p; p++, x += kw + gap) {
      char k[2] = {*p, 0};
      button(g, x, y, kw, kh, k, A_KB, *p, B_SOFT, &fM);
    }
    if (r == 1) button(g, x, y, kw, kh, "←", A_KBDEL, 0, B_SOFT, &fM);
  }
  int y = y0 + 3 * (kh + gap), wide = 2 * kw + gap, sp = 10 * kw + 9 * gap - 2 * wide - 2 * gap;
  button(g, x0, y, wide, kh, ui.kb >= 2 ? "abc" : "123", A_KBSYM, 0, B_SOFT, &fM);
  button(g, x0 + wide + gap, y, sp, kh, "", A_KB, ' ', B_SOFT, &fM);
  bool ok = len == 0 || (len >= 8 && len <= 63);
  button(g, x0 + wide + gap + sp + gap, y, wide, kh, "OK", A_KBOK, 0, B_MAIN, &fM, ok);
}

void menuNear(lgfx::LovyanGFX& g, const Ui& ui, const Info& in) {
  header(g, tr("Add device"));
  const int top = 54, rowH = 53, rows = (CH - top) / rowH;
  listArrows(g, ui, in.nearN, rows, W - 10 - 92);
  hairline(g, top);
  if (!in.nearN) {
    text(g, &fM, W / 2, 112, tr("No new Victron devices heard"), DIM, textdatum_t::middle_center, W - 40);
    text(g, &fS, W / 2, 142, tr("Turn on Instant readout in VictronConnect"), DIM, textdatum_t::middle_center, W - 40);
    text(g, &fS, W / 2, 164, tr("and bring the screen closer"), DIM, textdatum_t::middle_center, W - 40);
    return;
  }
  for (int r = 0; r < rows && ui.scroll + r < in.nearN; r++) {
    const Near& x = in.near[ui.scroll + r];
    int y = top + r * rowH;
    char t[96], m[24];
    macText(m, sizeof(m), x.mac);
    text(g, &fM, 22, y + 7, *x.name ? x.name : typeName(x.rt), x.readout ? INK : DIM, textdatum_t::top_left, 360);
    if (x.readout) snprintf(t, sizeof(t), "%s · %s · %d dBm", typeName(x.rt), m, x.rssi);
    else snprintf(t, sizeof(t), "%s · %s", m, tr("Instant readout is off"));
    text(g, &fS, 22, y + 31, t, x.readout ? DIM : WARN, textdatum_t::top_left, W - 100);
    if (x.readout) {
      g.fillCircle(W - 40, y + rowH / 2, 16, ACC_SOFT);
      text(g, &fM, W - 40, y + rowH / 2 + 1, "+", ACC, textdatum_t::middle_center);
      reg(0, y, W, rowH, A_NEAR, ui.scroll + r);
    }
    hairline(g, y + rowH);
  }
}

void menuKey(lgfx::LovyanGFX& g, const Ui& ui) {
  char t[96];
  snprintf(t, sizeof(t), tr("Key for %s"), ui.who);
  header(g, t);
  // where the key is in VictronConnect, with its words, and the MAC to check it is the same device
  text(g, &fS, 22, 60, "VictronConnect › Product info › Encryption data › SHOW", DIM, textdatum_t::top_left, W - 44);
  if (*ui.msg) {
    text(g, &fS, 22, 80, ui.msg, levelColor(ui.msgLevel), textdatum_t::top_left, W - 44);
  } else {
    char mac[16];
    snprintf(mac, sizeof(mac), "%012llx", (unsigned long long)(ui.mac & 0xFFFFFFFFFFFFULL));
    snprintf(t, sizeof(t), tr("Type the Encryption Key · MAC %s"), mac);
    text(g, &fS, 22, 80, t, INK, textdatum_t::top_left, W - 44);
  }
  // the key in groups of four, small letters as in VictronConnect, with the empty places marked
  char shown[48] = "";
  size_t len = strlen(ui.key), k = 0;
  for (size_t i = 0; i < 32; i++) {
    if (i && i % 4 == 0) shown[k++] = ' ';
    shown[k++] = i < len ? ui.key[i] : '_';
  }
  shown[k] = 0;
  text(g, &fM, W / 2, 114, shown, INK, textdatum_t::middle_center);
  static const char K[] = "0123456789abcdef";
  const int kw = 74, kh = 42, gap = 4, x0 = 9, y0 = 132;
  for (int i = 0; i < 18; i++) {
    int c = i % 6, r = i / 6, x = x0 + c * (kw + gap), y = y0 + r * (kh + gap);
    if (i < 16) {
      char s[2] = {K[i], 0};
      button(g, x, y, kw, kh, s, A_KEYCH, K[i], B_SOFT, &fL);
    } else if (i == 16) {
      button(g, x, y, kw, kh, "←", A_KEYDEL, 0, B_SOFT, &fL);
    } else {
      button(g, x, y, kw, kh, "OK", A_KEYOK, 0, B_MAIN, &fM, len == 32);
    }
  }
}

void menu(lgfx::LovyanGFX& g, Ui& ui, const scr::Dev* d, int n, const Info& in) {
  switch (ui.view) {
    case V_DEVICE: menuDevice(g, ui, d, n); break;
    case V_SETTINGS: menuSettings(g, ui, in); break;
    case V_NEAR: menuNear(g, ui, in); break;
    case V_KEY: menuKey(g, ui); break;
    case V_WIFI: menuWifi(g, ui, in); break;
    case V_NETS: menuNets(g, ui, in); break;
    case V_PASS: menuPass(g, ui); break;
    default: menuList(g, ui, d, n); break;
  }
}

void tabs(lgfx::LovyanGFX& g, Page p, const scr::Dev* d, int n, bool sun, bool demo) {
  Page P[4];
  const char* L[4];
  int k = 0;
  P[k] = P_HOME, L[k++] = tr("Overview");
  if (sun) P[k] = P_SOLAR, L[k++] = tr("Solar");
  P[k] = P_HIST, L[k++] = tr("History");
  P[k] = P_MENU, L[k++] = tr("Menu");
  g.fillRect(0, CH, W, TAB_H, BG);
  g.drawFastHLine(0, CH, W, LINE);
  scr::Level bad = worst(d, n);  // something wrong: a dot on Menu
  const int tw = W / k;
  for (int i = 0; i < k; i++) {
    int x = i * tw, wl = width(g, &fM, L[i]);
    bool on = P[i] == p;
    const lgfx::IFont* f = wl <= tw - 10 ? &fM : &fS;
    if (f == &fS) wl = width(g, f, L[i]);
    const int ty = CH + TAB_H / 2 + (demo ? 4 : 0);  // the demo's sign above
    text(g, f, x + tw / 2, ty, L[i], on ? INK : DIM, textdatum_t::middle_center, tw - 8);
    if (wl > tw - 8) wl = tw - 8;
    if (on) g.fillRoundRect(x + tw / 2 - wl / 2, CH + TAB_H - (demo ? 7 : 10), wl, 3, 1, ACC);
    if (P[i] == P_MENU) dot(g, x + tw / 2 + wl / 2 + 12 > x + tw - 6 ? x + tw - 8 : x + tw / 2 + wl / 2 + 12,
                            ty - 6, bad);
    reg(x, CH, tw, TAB_H, A_TAB, P[i]);
  }
}

uint8_t stepTo(uint8_t v, int dir, const uint8_t* steps, int n) {
  int i = 0;
  while (i < n - 1 && steps[i] < v) i++;
  i += dir;
  return steps[i < 0 ? 0 : i >= n ? n - 1 : i];
}

}  // namespace

void loadFonts() {
  static bool done = false;
  if (done) return;
  done = true;
  wS.set(FONT_S, FONT_S_LEN), fS.loadFont(&wS);
  wM.set(FONT_M, FONT_M_LEN), fM.loadFont(&wM);
  wL.set(FONT_L, FONT_L_LEN), fL.loadFont(&wL);
  wH.set(FONT_H, FONT_H_LEN), fH.loadFont(&wH);
}

void draw(lgfx::LovyanGFX& g, Ui& ui, const scr::Dev* d, int n, const Info& in, uint32_t ms) {
  nb = 0;
  homePulse = false;
  th = ui.night ? &NIGHT : &DAY;
  g.fillScreen(BG);
  // the solar page and graph are there only while a solar charger is added
  demoNow = in.demo;
  bool sun = false;
  for (int i = 0; i < n && !sun; i++) sun = d[i].rt == vble::REC_SOLAR;
  if (!sun && ui.page == P_SOLAR) ui.page = P_HOME;
  if (!sun && ui.histQ == hist::Q_PV) ui.histQ = hist::Q_SOC;
  switch (ui.page) {
    case P_HOME: home(g, ui, d, n, in, ms); break;
    case P_SOLAR: solarPage(g, d, n, in); break;
    case P_HIST: history(g, ui, in, sun); break;
    default: menu(g, ui, d, n, in); break;
  }
  tabs(g, ui.page, d, n, sun, in.demo);
  if (in.demo) {  // never mistaken for the real boat: DEMO at the top of the tabs
    const char* dm = "DEMO";
    int w = width(g, &fS, dm) + 18;
    g.fillRoundRect(W / 2 - w / 2, CH + 2, w, 17, 8, WARN);
    text(g, &fS, W / 2, CH + 11, dm, BG, textdatum_t::middle_center);
  }
}

bool pulsing() { return homePulse; }

void drawPulse(lgfx::LovyanGFX& g, uint32_t ms, int& x, int& y, int& w, int& h) {
  enginePulse(g, ms, homePulse);
  x = HOME_RX - 2, y = 18, w = W - HOME_RX - 6, h = 26;
}

void splash(lgfx::LovyanGFX& g, const char* line, bool night) {
  th = night ? &NIGHT : &DAY;
  g.fillScreen(BG);
  text(g, &fL, W / 2, H / 2 - 20, "Victron Display", INK, textdatum_t::middle_center);
  text(g, &fM, W / 2, H / 2 + 26, line, DIM, textdatum_t::middle_center);
}

// ------------------------------------------------------------ update ----

namespace {
constexpr int UPD_CX = W / 2, UPD_CY = 92, UPD_R = 28;               // the ring of dots
constexpr int UPD_BX = 80, UPD_BY = 196, UPD_BW = W - 160, UPD_BH = 10;  // the bar

void updRing(lgfx::LovyanGFX& g, uint32_t ms) {
  g.fillRect(UPD_CX - UPD_R - 8, UPD_CY - UPD_R - 8, 2 * UPD_R + 16, 2 * UPD_R + 16, BG);
  constexpr int N = 12;
  const int head = (int)(ms / 90 % N);  // once round in about a second
  for (int i = 0; i < N; i++) {
    int behind = (head - i + N) % N;      // 0: the head, then fading behind it
    float k = behind < 7 ? 1.0f - behind / 7.0f : 0.0f;
    float a = i * 6.2831853f / N - 1.5707963f;
    int x = UPD_CX + (int)lroundf(UPD_R * cosf(a)), y = UPD_CY + (int)lroundf(UPD_R * sinf(a));
    g.fillSmoothCircle(x, y, behind == 0 ? 5 : 4, mix(LINE, ACC, k));
  }
}

void updBar(lgfx::LovyanGFX& g, float p, uint32_t ms) {
  g.fillRect(UPD_BX - 4, UPD_BY - 4, UPD_BW + 8, UPD_BH + 8, BG);
  g.fillSmoothRoundRect(UPD_BX, UPD_BY, UPD_BW, UPD_BH, UPD_BH / 2, LINE);
  if (p < 0) {  // not known yet: a piece going back and forth
    const int seg = UPD_BW / 4;
    float t = (ms % 1600) / 1600.0f, e = 0.5f - 0.5f * cosf(t * 6.2831853f);
    g.fillSmoothRoundRect(UPD_BX + (int)lroundf(e * (UPD_BW - seg)), UPD_BY, seg, UPD_BH, UPD_BH / 2, ACC);
    return;
  }
  int w = (int)lroundf(UPD_BW * (p > 1 ? 1 : p));
  if (w < UPD_BH) w = UPD_BH;
  g.fillSmoothRoundRect(UPD_BX, UPD_BY, w, UPD_BH, UPD_BH / 2, ACC);
  // a light gleam running over the filled part, so it moves while a slow piece comes in
  if (w > 3 * UPD_BH) {
    int gx = UPD_BX + (int)((ms / 4) % (uint32_t)(w + 40)) - 20;
    for (int dx = -14; dx <= 14; dx++) {
      int x = gx + dx;
      if (x < UPD_BX + UPD_BH / 2 || x >= UPD_BX + w - UPD_BH / 2) continue;
      float k = 0.35f * (1 - fabsf(dx) / 14.0f);
      g.drawFastVLine(x, UPD_BY + 1, UPD_BH - 2, mix(ACC, BG, k));
    }
  }
}
}  // namespace

void updateScreen(lgfx::LovyanGFX& g, bool night, const char* title, const char* line, const char* note,
                  float progress, uint32_t ms) {
  th = night ? &NIGHT : &DAY;
  g.fillScreen(BG);
  updRing(g, ms);
  text(g, &fL, W / 2, 160, title, INK, textdatum_t::middle_center, W - 40);
  updBar(g, progress, ms);
  text(g, &fM, W / 2, 232, line, DIM, textdatum_t::middle_center, W - 40);
  if (note && *note) text(g, &fS, W / 2, 276, note, WARN, textdatum_t::middle_center, W - 40);
}

void updateAnim(lgfx::LovyanGFX& g, float progress, uint32_t ms, int rects[2][4]) {
  updRing(g, ms);
  updBar(g, progress, ms);
  const int ring[4] = {UPD_CX - UPD_R - 8, UPD_CY - UPD_R - 8, 2 * UPD_R + 16, 2 * UPD_R + 16};
  const int bar[4] = {UPD_BX - 4, UPD_BY - 4, UPD_BW + 8, UPD_BH + 8};
  for (int k = 0; k < 4; k++) rects[0][k] = ring[k], rects[1][k] = bar[k];
}

bool hit(int x, int y, int& rx, int& ry, int& rw, int& rh) {
  for (int i = nb - 1; i >= 0; i--)
    if (x >= btns[i].x && x < btns[i].x + btns[i].w && y >= btns[i].y && y < btns[i].y + btns[i].h) {
      rx = btns[i].x, ry = btns[i].y, rw = btns[i].w, rh = btns[i].h;
      return true;
    }
  return false;
}

void pressedLook(uint16_t* buf, int w, int h, int rx, int ry, int rw, int rh) {
  if (!buf) return;
  if (rx < 0) rw += rx, rx = 0;
  if (ry < 0) rh += ry, ry = 0;
  if (rx + rw > w) rw = w - rx;
  if (ry + rh > h) rh = h - ry;
  if (rw <= 0 || rh <= 0) return;
  auto pack = [](uint32_t c) {  // 0xRRGGBB as the panel takes it
    uint16_t v = (uint16_t)(((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c & 0xFF) >> 3));
    return (uint16_t)(v << 8 | v >> 8);
  };
  const uint16_t bg = pack(BG);
  uint32_t nbg = 0;
  for (int y = ry; y < ry + rh; y++)
    for (int x = rx; x < rx + rw; x++) nbg += buf[y * w + x] == bg;
  // mostly its own colour: a button, so not its round corners; mostly the page: a row or a tab
  const bool button = nbg < (uint32_t)rw * rh / 2;
  const int k = button ? 100 : 32;  // of 256, towards the ink: darker by day, lighter at night
  const int ir = (INK >> 16) & 0xFF, ig = (INK >> 8) & 0xFF, ib = INK & 0xFF;
  for (int y = ry; y < ry + rh; y++)
    for (int x = rx; x < rx + rw; x++) {
      uint16_t& p = buf[y * w + x];
      if (button && p == bg) continue;
      uint16_t v = (uint16_t)(p << 8 | p >> 8);
      int r = (v >> 8) & 0xF8, g = (v >> 3) & 0xFC, b = (v << 3) & 0xF8;
      r += (ir - r) * k / 256, g += (ig - g) * k / 256, b += (ib - b) * k / 256;
      v = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
      p = (uint16_t)(v << 8 | v >> 8);
    }
}

bool press(Ui& ui, int x, int y, const scr::Dev* d, int n, const Info& in, const Actions& a) {
  const Btn* b = nullptr;
  for (int i = nb - 1; i >= 0; i--)  // the last drawn lies on top
    if (x >= btns[i].x && x < btns[i].x + btns[i].w && y >= btns[i].y && y < btns[i].y + btns[i].h) {
      b = &btns[i];
      break;
    }
  if (!b) return false;
  static const uint8_t LIGHT[] = {5, 10, 20, 35, 50, 70, 100}, VOL[] = {10, 20, 35, 50, 70, 85, 100},
                       SLEEP[] = {1, 2, 5, 10, 30, 0},  // minutes; 0 = never, after 30
                       IDLE[] = {2, 5, 10, 20, 30, 50, 100},  // 0.1 A
                       ALARM[] = {0, 10, 15, 20, 25, 30, 40, 50};  // %, 0 = off
  bool keepMsg = false;
  switch (b->act) {
    case A_TAB:  // Menu always opens on the device list
      ui.page = (Page)b->arg;
      ui.view = V_LIST;
      ui.scroll = 0;
      break;
    case A_SAY:  // also silences the alarm
      if (a.say) a.say();
      break;
    case A_SETTINGS: ui.view = V_SETTINGS; break;
    case A_WIFI_OPEN: ui.view = V_WIFI; break;
    case A_WIFI_MODE:
      if (a.wifi) a.wifi((uint8_t)b->arg);
      break;
    case A_NETS:
    case A_SCAN:
      if (a.wifiScan) a.wifiScan();
      if (b->act == A_NETS) ui.view = V_NETS, ui.scroll = 0;
      break;
    case A_NET:
      if (b->arg < in.netsN) {
        const WifiNet& x = in.nets[b->arg];
        snprintf(ui.ssid, sizeof(ui.ssid), "%s", x.ssid);
        ui.pass[0] = 0;
        ui.kb = 0;
        if (x.open && a.wifiJoin) {  // nothing to type
          const char* err = a.wifiJoin(ui.ssid, "");
          if (err) snprintf(ui.msg, sizeof(ui.msg), "%s", tr(err)), keepMsg = true;
          ui.view = V_WIFI;
        } else {
          ui.view = V_PASS;
        }
      }
      break;
    case A_KB: {
      size_t l = strlen(ui.pass);
      if (l < 63) ui.pass[l] = (char)b->arg, ui.pass[l + 1] = 0;
      if (ui.kb == 1) ui.kb = 0;  // a capital: one letter
      break;
    }
    case A_KBDEL: {
      size_t l = strlen(ui.pass);
      if (l) ui.pass[l - 1] = 0;
      break;
    }
    case A_KBSHIFT: ui.kb = ui.kb == 0 ? 1 : ui.kb == 1 ? 0 : ui.kb == 2 ? 3 : 2; break;
    case A_KBSYM: ui.kb = ui.kb >= 2 ? 0 : 2; break;
    case A_KBOK: {
      size_t l = strlen(ui.pass);
      if ((l && l < 8) || !a.wifiJoin) return false;
      const char* err = a.wifiJoin(ui.ssid, ui.pass);
      if (err) {
        snprintf(ui.msg, sizeof(ui.msg), "%s", tr(err));
        ui.msgLevel = scr::L_BAD;
        keepMsg = true;
      } else {
        memset(ui.pass, 0, sizeof(ui.pass));  // saved by main; not kept here
        ui.view = V_WIFI;
      }
      break;
    }
    case A_UPD_CHECK:
    case A_UPD_INSTALL: {
      const char* err = nullptr;
      if (b->act == A_UPD_CHECK) err = a.updCheck ? a.updCheck() : "";
      else err = a.updInstall ? a.updInstall() : "";
      snprintf(ui.msg, sizeof(ui.msg), "%s",
               err ? tr(err) : tr(b->act == A_UPD_CHECK ? "Restarting to check …" : "Restarting to install …"));
      ui.msgLevel = err ? scr::L_BAD : scr::L_INFO;
      keepMsg = true;
      break;
    }
    case A_DEMO:  // on: straight to the overview to see it
      if (a.demo) a.demo(!in.demo);
      if (!in.demo) ui.page = P_HOME, ui.view = V_LIST, ui.scroll = 0;
      break;
    case A_N2K:
      if (a.n2k) a.n2k(!in.n2kOn);
      snprintf(ui.msg, sizeof(ui.msg), "%s", tr("Restarting …"));
      ui.msgLevel = scr::L_INFO;
      keepMsg = true;
      break;
    case A_LANG:
      scr::lang = (scr::lang + 1) % scr::LANG_COUNT;  // English, Svenska, Suomi
      ui.settingsChanged = true;
      break;
    case A_DIM: ui.bright = stepTo(ui.bright, -1, LIGHT, 7); ui.settingsChanged = true; break;
    case A_BRIGHT: ui.bright = stepTo(ui.bright, 1, LIGHT, 7); ui.settingsChanged = true; break;
    case A_FLIP: ui.flip = !ui.flip; ui.settingsChanged = true; break;
    case A_THEME: ui.night = !ui.night; ui.settingsChanged = true; break;
    case A_VOICE: ui.voice = !ui.voice; ui.settingsChanged = true; break;
    case A_VOL_DN: ui.volume = stepTo(ui.volume, -1, VOL, 7); ui.settingsChanged = true; break;
    case A_VOL_UP: ui.volume = stepTo(ui.volume, 1, VOL, 7); ui.settingsChanged = true; break;
    case A_HIST_Q: ui.histQ = (uint8_t)b->arg; break;
    case A_HIST_RANGE: ui.histRange = (uint8_t)b->arg; break;
    case A_SOLAR_GRAPH:  // the solar graph, larger, on the history page
      ui.page = P_HIST, ui.histQ = hist::Q_PV, ui.histRange = 0;
      break;
    case A_ALARM_DN: ui.alarmSoc = stepTo(ui.alarmSoc, -1, ALARM, 8); ui.settingsChanged = true; break;
    case A_ALARM_UP: ui.alarmSoc = stepTo(ui.alarmSoc, 1, ALARM, 8); ui.settingsChanged = true; break;
    case A_IDLE_DN: ui.idleTenths = stepTo(ui.idleTenths, -1, IDLE, 7); ui.settingsChanged = true; break;
    case A_IDLE_UP: ui.idleTenths = stepTo(ui.idleTenths, 1, IDLE, 7); ui.settingsChanged = true; break;
    case A_SLEEP_DN:
    case A_SLEEP_UP: {
      int i = 0;
      while (i < 5 && SLEEP[i] != ui.sleepMin) i++;  // an unknown value counts as never
      i += b->act == A_SLEEP_UP ? 1 : -1;
      ui.sleepMin = SLEEP[i < 0 ? 0 : i > 5 ? 5 : i];
      ui.settingsChanged = true;
      break;
    }
    case A_BACK:
      ui.view = ui.view == V_KEY ? V_NEAR : ui.view == V_WIFI ? V_SETTINGS : ui.view == V_NETS ? V_WIFI
              : ui.view == V_PASS ? V_NETS : V_LIST;
      memset(ui.pass, 0, sizeof(ui.pass));
      ui.scroll = 0;
      break;
    case A_ADD: ui.view = V_NEAR; ui.scroll = 0; break;
    case A_DEV: ui.view = V_DEVICE; ui.sel = b->arg; ui.armed = false; break;
    case A_NEAR:
      if (b->arg < in.nearN) {
        const Near& x = in.near[b->arg];
        ui.mac = x.mac;
        snprintf(ui.who, sizeof(ui.who), "%s", *x.name ? x.name : typeName(x.rt));
        ui.key[0] = 0;
        ui.view = V_KEY;
      }
      break;
    case A_KEYCH: {
      size_t l = strlen(ui.key);
      if (l < 32) ui.key[l] = (char)b->arg, ui.key[l + 1] = 0;
      break;
    }
    case A_KEYDEL: {
      size_t l = strlen(ui.key);
      if (l) ui.key[l - 1] = 0;
      break;
    }
    case A_KEYOK: {
      if (strlen(ui.key) != 32 || !a.addDevice) return false;
      uint8_t k[16];
      for (int i = 0; i < 16; i++) {
        auto hx = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
        k[i] = (uint8_t)(hx(ui.key[2 * i]) << 4 | hx(ui.key[2 * i + 1]));
      }
      const char* err = a.addDevice(ui.mac, k);
      if (err) {
        snprintf(ui.msg, sizeof(ui.msg), "%s", tr(err));
        ui.msgLevel = scr::L_BAD;
        keepMsg = true;
      } else {
        snprintf(ui.msg, sizeof(ui.msg), tr("%s added. The key fits."), ui.who);
        ui.msgLevel = scr::L_OK;
        keepMsg = true;
        ui.view = V_LIST;
        ui.scroll = 0;
      }
      break;
    }
    case A_DELETE:
      if (!ui.armed) {
        ui.armed = true;
        return true;
      }
      if (a.deleteDevice && ui.sel >= 0 && ui.sel < n) a.deleteDevice(ui.sel);
      ui.armed = false;
      ui.view = V_LIST;
      ui.scroll = 0;
      break;
    case A_UP: if (ui.scroll > 0) ui.scroll -= 3; if (ui.scroll < 0) ui.scroll = 0; break;
    case A_DOWN: ui.scroll += 3; break;
  }
  if (b->act != A_DELETE) ui.armed = false;
  if (!keepMsg && b->act != A_KEYCH && b->act != A_KEYDEL) ui.msg[0] = 0;
  (void)d;
  return true;
}

}  // namespace screen
