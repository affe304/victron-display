#include "screen_draw.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "demo.h"
#include "fonts.h"
#include "icons.h"

namespace screen {
namespace {

using lgfx::textdatum_t;
using scr::tr;

// The look of the design (7b and 7c on the design canvas): a warm grey page, white cards with thin
// blue-grey edges, and one blue for what is on and for where the energy flows. Night: the same, dark.
struct Theme {
  uint32_t bg, card, edge, acc, accInk, ink, dim, unit, faint, off, fill, fillUnit, fillLine, chg, dis, ok, warn,
      bad, badEdge, sun, sunSoft, grid, accSoft, okSoft, spark;
};
constexpr Theme DAY{
    0xE6E5E0U, 0xFFFFFFU, 0xB9C3CEU, 0x3B78C2U, 0xFFFFFFU,  // page, card, edge, blue, on blue
    0x1C2126U, 0x4A535CU, 0x727A82U, 0x6B737BU, 0xB0B7BEU,  // ink, labels, units, faint figures, not available
    0xA3C3E8U, 0x3F5064U, 0x6F95C4U,                        // the battery's fill, units and line on it
    0x12401FU, 0x4A2600U,                                   // charging, discharging
    0x2B8A57U, 0xC77D14U, 0xA3281AU, 0xD8A39CU,             // ok, warning, fault, Delete's edge
    0xC98A10U, 0xF7E3B5U, 0xE5E8EBU, 0xDCE8F6U, 0xDDF0E3U,  // sun, its area, grid, blue area, engine shade
    0xFFFFFFU};                                             // the dot running along a line
constexpr Theme NIGHT{
    0x0E1316U, 0x182025U, 0x34414BU, 0x6FA3E0U, 0x0E1316U,
    0xE4E9ECU, 0x9AA6AEU, 0x7F8B93U, 0x7F8B93U, 0x4A5660U,
    0x24415FU, 0xA9BDD4U, 0x3E6893U,
    0x8FD8A8U, 0xF0B46EU,
    0x5DBE86U, 0xE6A040U, 0xEE7B6FU, 0x7A3A33U,
    0xE3AE3FU, 0x3E3319U, 0x253039U, 0x1D3046U, 0x1B3326U,
    0xE4E9ECU};
// Red night: everything in reds on black, nothing white or blue, so the eyes keep used to the dark
// (like the boat's instruments at night). Ok, warning and fault differ by brightness.
constexpr Theme RED{
    0x000000U, 0x120302U, 0x3A0B08U, 0xB8261CU, 0x000000U,
    0xE2503FU, 0xA8382CU, 0x8C2E25U, 0x8C2E25U, 0x4A1510U,
    0x3A0A07U, 0xD04A3AU, 0x7A1C14U,
    0xFF7258U, 0xC23A2AU,
    0xD24634U, 0xFF8048U, 0xFF3C2AU, 0x6A1A12U,
    0xE0602AU, 0x2A0C05U, 0x200605U, 0x2A0805U, 0x220704U,
    0xFF9078U};
// Ocean: deep blue with a sea-green accent
constexpr Theme OCEAN{
    0x0A1A2CU, 0x10263DU, 0x26496CU, 0x2BB3C9U, 0x06202AU,
    0xE6F1F7U, 0x96B0C4U, 0x8099ADU, 0x8099ADU, 0x42596FU,
    0x154C69U, 0xAAD6E8U, 0x3283A4U,
    0x8EE3B5U, 0xF3C27AU,
    0x4FCB8EU, 0xF0A443U, 0xF07A6CU, 0x7A3A36U,
    0xF2C14EU, 0x3A3420U, 0x1A3450U, 0x123E52U, 0x123A30U,
    0xE6F1F7U};
// Sand: warm and light, with a green-blue accent
constexpr Theme SAND{
    0xEDE5D8U, 0xFFFCF6U, 0xCDBEA6U, 0x2E7D74U, 0xFFFFFFU,
    0x2A241CU, 0x5C5244U, 0x7A6F5FU, 0x776C5DU, 0xB8AD9BU,
    0xB3D9D2U, 0x2C4D48U, 0x5DA59BU,
    0x174A2AU, 0x5A2E00U,
    0x2F8A4FU, 0xC27A12U, 0xA8321FU, 0xDDA79CU,
    0xC98A10U, 0xF5E3B8U, 0xE6DDCEU, 0xD6EAE6U, 0xDDEEDDU,
    0xFFFFFFU};
// Sunlight: black on white, strong colours, for reading in bright sun
constexpr Theme SUN_TH{
    0xFFFFFFU, 0xFFFFFFU, 0x1A1A1AU, 0x0050C8U, 0xFFFFFFU,
    0x000000U, 0x1E1E1EU, 0x2E2E2EU, 0x3A3A3AU, 0x8A8A8AU,
    0x9CC2F0U, 0x08203FU, 0x2A64B8U,
    0x004A1AU, 0x5A2A00U,
    0x007A33U, 0xB06400U, 0xC0160AU, 0xE0928AU,
    0xB07800U, 0xF8E2A8U, 0xD0D0D0U, 0xD6E4FAU, 0xD3EDD9U,
    0xFFFFFFU};
const Theme* const THEMES[T_COUNT] = {&DAY, &NIGHT, &RED, &OCEAN, &SAND, &SUN_TH};
const Theme* themeOf(uint8_t t) { return THEMES[t < T_COUNT ? t : 0]; }
const Theme* th = &DAY;
// White on a filled red or orange (alerts, DEMO) and the toggle's knob: in red night no white at all
uint32_t onFill() { return th == &RED ? 0x000000U : 0xFFFFFFU; }
uint32_t knob() { return th == &RED ? th->ink : 0xFFFFFFU; }
#define BG (th->bg)
#define CARD (th->card)
#define EDGE (th->edge)
#define ACC (th->acc)
#define ACC_INK (th->accInk)
#define INK (th->ink)
#define DIM (th->dim)
#define UNIT (th->unit)
#define FAINT (th->faint)
#define OFF (th->off)
#define FILL (th->fill)
#define FILL_UNIT (th->fillUnit)
#define FILL_LINE (th->fillLine)
#define CHG (th->chg)
#define DIS (th->dis)
#define OK (th->ok)
#define WARN (th->warn)
#define BAD (th->bad)
#define BAD_EDGE (th->badEdge)
#define SUN (th->sun)
#define SUN_SOFT (th->sunSoft)
#define GRID (th->grid)
#define ACC_SOFT (th->accSoft)
#define OK_SOFT (th->okSoft)
#define SPARK (th->spark)

lgfx::PointerWrapper wT, wTB, wS, wSM, wSB, wH2, wR, wM, wL, wV, wB, wX;
lgfx::VLWfont fT, fTB, fS, fSM, fSB, fH2, fR, fM, fL, fV, fB, fX;

// ------------------------------------------------------------- buttons ----
// Every page registers its buttons while it is drawn; press() looks them up.
enum Act : uint8_t {
  A_TAB, A_SAY, A_SETTINGS, A_WIFI, A_N2K, A_LANG, A_DIM, A_BRIGHT, A_FLIP, A_THEME, A_VOICE, A_VOL_DN, A_VOL_UP,
  A_SLEEP_DN, A_SLEEP_UP, A_IDLE_DN, A_IDLE_UP, A_ALARM_DN, A_ALARM_UP, A_HIST_Q, A_HIST_RANGE, A_SOLAR_GRAPH, A_DEMO, A_WIFI_OPEN, A_WIFI_MODE, A_NETS, A_NET, A_SCAN, A_KB,
  A_KBDEL, A_KBSHIFT, A_KBSYM, A_KBOK, A_UPD_CHECK, A_UPD_INSTALL, A_BACK, A_ADD, A_DEV, A_NEAR, A_KEYCH, A_KEYDEL, A_KEYOK, A_DELETE, A_UP, A_DOWN,
  A_BACKUP_OPEN, A_BK_SAVE, A_BK_RESTORE, A_GROUP, A_CHARGES, A_START_DN, A_START_UP, A_THEME_OPEN, A_FACTORY, A_ASK_YES, A_ASK_NO, A_SWAP, A_HANDOVER
};
struct Btn { int16_t x, y, w, h; Act act; int16_t arg; bool round; };  // round: a card of its own, as wide
Btn btns[56];
int nb = 0;
void reg(int x, int y, int w, int h, Act a, int arg = 0, bool round = false) {
  if (nb < (int)(sizeof(btns) / sizeof(btns[0])))
    btns[nb++] = {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, a, (int16_t)arg, round};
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

int width(lgfx::LovyanGFX& g, const lgfx::IFont* f, const char* s) {
  g.setFont(f);
  return g.textWidth(s);
}

uint32_t mix(uint32_t a, uint32_t b, float t) {  // a to b, t 0..1
  auto ch = [&](int sh) { return (uint32_t)lroundf(((a >> sh) & 255) * (1 - t) + ((b >> sh) & 255) * t) << sh; };
  return ch(16) | ch(8) | ch(0);
}

// One or two lines on baselines y and y + lineH, broken at the last space where the first fits
void wrap(lgfx::LovyanGFX& g, const lgfx::IFont* f, int x, int y, const char* s, uint32_t col, int maxW, int lineH) {
  if (width(g, f, s) <= maxW) {
    text(g, f, x, y, s, col, textdatum_t::baseline_left);
    return;
  }
  char a[160];
  snprintf(a, sizeof(a), "%s", s);
  // not before a unit or a sign that belongs to the figure before it ("20 %", "4,2 A")
  auto unitNext = [&](int i) {
    static const char* const U[] = {"%", "A", "V", "W", "Ah", "Wh", "kWh", "°C", "s", "min", "h", "dBm", "→", "->"};
    const char* p = a + i + 1;
    size_t l = strcspn(p, " ");
    for (const char* u : U)
      if (strlen(u) == l && !strncmp(p, u, l)) return true;
    return false;
  };
  int cut = -1;
  for (int i = 0; a[i]; i++)
    if (a[i] == ' ' && !unitNext(i)) {
      a[i] = 0;
      if (g.textWidth(a) <= maxW) cut = i;
      a[i] = ' ';
    }
  if (cut < 0) {
    text(g, f, x, y, s, col, textdatum_t::baseline_left, maxW);
    return;
  }
  a[cut] = 0;
  text(g, f, x, y, a, col, textdatum_t::baseline_left, maxW);
  text(g, f, x, y + lineH, a + cut + 1, col, textdatum_t::baseline_left, maxW);
}

// An icon from icons.h in col, blended with what is under it
void icon(lgfx::LovyanGFX& g, const Mask& m, int x, int y, uint32_t col) {
  for (int r = 0; r < m.h; r++)
    for (int c = 0; c < m.w; c++) {
      uint8_t a = m.a[r * m.w + c];
      if (a > 250) g.drawPixel(x + c, y + r, col);
      else if (a > 6) g.fillRectAlpha(x + c, y + r, 1, 1, a, col);
    }
}

// A card with round corners and an edge 1.5 px wide, as in the design: a whole pixel and a half one
void card(lgfx::LovyanGFX& g, int x, int y, int w, int h, uint32_t edge, uint32_t fill, int r = 6) {
  if (edge == fill) {
    g.fillSmoothRoundRect(x, y, w, h, r, fill);
    return;
  }
  g.fillSmoothRoundRect(x, y, w, h, r, edge);
  g.fillSmoothRoundRect(x + 1, y + 1, w - 2, h - 2, r - 1, mix(edge, fill, 0.5f));
  g.fillSmoothRoundRect(x + 2, y + 2, w - 4, h - 4, r - 2, fill);
}
void card(lgfx::LovyanGFX& g, int x, int y, int w, int h, uint32_t edge) { card(g, x, y, w, h, edge, CARD); }

// A figure with its unit after it in the same font, the unit in its own colour, standing on
// baseline y; narrowed to maxW if it is wider. align: 0 left of x, 1 centred on it, 2 right of it.
int figure(lgfx::LovyanGFX& g, const lgfx::IFont* f, int x, int y, const char* num, const char* unit, uint32_t col,
           uint32_t ucol, int maxW, int align = 0, float size = 1) {
  int wn = width(g, f, num), wu = *unit ? width(g, f, unit) : 0;
  float k = size;
  if ((wn + wu) * k > maxW) k = (float)maxW / (wn + wu);
  if (k < 0.55f) k = 0.55f;
  int tw = (int)lroundf((wn + wu) * k), x0 = align == 0 ? x : align == 1 ? x - tw / 2 : x - tw;
  g.setTextSize(k);
  text(g, f, x0, y, num, col, textdatum_t::baseline_left);
  if (*unit) text(g, f, x0 + (int)lroundf(wn * k), y, unit, ucol, textdatum_t::baseline_left);
  g.setTextSize(1);
  return tw;
}

// Pieces of text one after the other in their own colours, as "12,96V · −9,4A"
struct Piece { const char* s; uint32_t c; };
void pieces(lgfx::LovyanGFX& g, const lgfx::IFont* f, int x, int y, const Piece* p, int n, int align = 0) {
  int tw = 0;
  for (int i = 0; i < n; i++) tw += width(g, f, p[i].s);
  int cx = align == 0 ? x : align == 1 ? x - tw / 2 : x - tw;
  for (int i = 0; i < n; i++) {
    text(g, f, cx, y, p[i].s, p[i].c, textdatum_t::baseline_left);
    cx += width(g, f, p[i].s);
  }
}

enum Style : uint8_t { B_SOFT, B_MAIN, B_QUIET, B_DANGER, B_ALERT, B_ACC };
void button(lgfx::LovyanGFX& g, int x, int y, int w, int h, const char* lbl, Act a, int arg = 0, Style st = B_SOFT,
            const lgfx::IFont* f = nullptr, bool on = true) {
  uint32_t edge = EDGE, fill = CARD, col = INK;
  switch (st) {
    case B_MAIN: edge = fill = ACC, col = ACC_INK; break;
    case B_DANGER: edge = BAD_EDGE, col = BAD; break;
    case B_ALERT: edge = fill = BAD, col = onFill(); break;
    case B_ACC: edge = ACC, col = ACC; break;
    default: break;
  }
  if (!on) edge = EDGE, fill = CARD, col = OFF;
  card(g, x, y, w, h, edge, fill);
  text(g, f ? f : &fSM, x + w / 2, y + h / 2 + 1, lbl, col, textdatum_t::middle_center, w - 8);
  if (on) reg(x, y, w, h, a, arg, true);
}

// An icon on a button: the list's up and down
void iconButton(lgfx::LovyanGFX& g, int x, int y, int w, int h, const Mask& m, Act a, bool on) {
  card(g, x, y, w, h, on ? ACC : EDGE);
  icon(g, m, x + (w - m.w) / 2, y + (h - m.h) / 2, on ? ACC : OFF);
  if (on) reg(x, y, w, h, a, 0, true);
}

// − value +, the value w wide between the two
void stepper(lgfx::LovyanGFX& g, int x, int y, const char* value, Act dn, Act up, int w = 84, int bs = 32) {
  button(g, x, y, bs, bs, "−", dn, 0, B_SOFT, &fR);
  text(g, width(g, &fS, value) <= w - 4 ? &fS : &fT, x + bs + w / 2, y + bs / 2 + 1, value, INK,
       textdatum_t::middle_center, w - 2);
  button(g, x + bs + w, y, bs, bs, "+", up, 0, B_SOFT, &fR);
}

// A switch, on to the right
void toggle(lgfx::LovyanGFX& g, int x, int y, bool on, uint32_t col) {
  g.fillSmoothRoundRect(x, y, 46, 26, 13, on ? col : EDGE);
  g.fillSmoothCircle(on ? x + 33 : x + 13, y + 13, 10, knob());
}

// Choices side by side in one card, the chosen one filled. w: each one's width.
int segmented(lgfx::LovyanGFX& g, int x, int y, int h, const char* const* lb, const int* w, int n, int sel, Act a,
              const lgfx::IFont* f, int argBase = 0) {
  int tw = 6;
  for (int i = 0; i < n; i++) tw += w[i];
  card(g, x, y, tw, h, EDGE);
  int cx = x + 3;
  for (int i = 0; i < n; i++) {
    if (i == sel) g.fillSmoothRoundRect(cx, y + 3, w[i], h - 6, 4, ACC);
    text(g, f, cx + w[i] / 2, y + h / 2 + 1, lb[i], i == sel ? ACC_INK : INK, textdatum_t::middle_center, w[i] - 4);
    reg(cx, y, w[i], h, a, argBase + i);
    cx += w[i];
  }
  return tw;
}

const char* typeName(uint8_t rt) {
  switch (rt) {
    case vble::REC_BATTERY_MONITOR: return tr("Battery monitor");
    case vble::REC_BMS: return tr("Battery");
    case vble::REC_ORION_XS: return "Orion XS";
    case vble::REC_DCDC: return tr("DC-DC charger");
    case vble::REC_SOLAR: return tr("Solar charger");
    case vble::REC_AC_CHARGER: return tr("Shore charger");
    case 0: return tr("Not heard yet");
  }
  return tr("Victron device");
}

scr::Level worst(const scr::Dev* d, int n) {
  scr::Level w = scr::L_OK;
  for (int i = 0; i < n; i++) {
    scr::Level l = scr::summary(d[i]).level;
    if (l > w) w = l;
  }
  return w;
}

// The overview's cards and their devices: a tap on a card opens them
enum Group : uint8_t { G_ALL, G_ENGINE, G_SOLAR, G_BATTERY, G_LOADS, G_SHORE };
bool inGroup(const scr::Dev& x, uint8_t g) {
  const uint8_t rt = x.rt;
  const bool eng = scr::engineCharger(x), sol = rt == vble::REC_SOLAR, shore = scr::shoreCharger(x);
  const bool bat = rt == vble::REC_BATTERY_MONITOR || rt == vble::REC_BMS || rt == vble::REC_SMART_LITHIUM;
  switch (g) {
    case G_ENGINE: return eng;
    case G_SOLAR: return sol;
    case G_BATTERY: return bat;
    case G_SHORE: return shore;
    case G_LOADS: return !eng && !sol && !bat && !shore;  // chargers of another battery, and the rest
    default: return true;
  }
}
int groupCount(const scr::Dev* d, int n, uint8_t g, int* first = nullptr) {
  int k = 0;
  for (int i = 0; i < n; i++)
    if (inGroup(d[i], g)) {
      if (!k && first) *first = i;
      k++;
    }
  return k;
}
const char* groupTitle(uint8_t g) {
  switch (g) {
    case G_ENGINE: return tr("Engine");
    case G_SOLAR: return tr("Solar");
    case G_BATTERY: return tr("Battery");
    case G_LOADS: return tr("Loads");
    case G_SHORE: return tr("Shore");
    default: return tr("Devices");
  }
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

// How long ago: "just now", "4 min ago", "3 h ago", "2 days ago"
void agoText(char* out, size_t n, uint32_t sec) {
  uint32_t m = (sec + 30) / 60;
  if (m < 1) snprintf(out, n, "%s", tr("just now"));
  else if (m < 90) snprintf(out, n, tr("%u min ago"), (unsigned)m);
  else if (m < 48 * 60) snprintf(out, n, tr("%u h ago"), (unsigned)((m + 30) / 60));
  else snprintf(out, n, tr("%u days ago"), (unsigned)(m / 1440));
}

// Amperes: one decimal under 100
void amps(char* out, size_t n, double a) { scr::fmt(out, n, true, a, fabs(a) < 99.95 ? 1 : 0, ""); }

// ------------------------------------------------------------- overview ----
// The design's places (7b, 7c): what charges on the left, the battery in the middle, what uses the
// power on the right, and lines between them that turn blue with a dot running along while energy flows.
constexpr int SRC_X = 10, SRC_W = 130, SRC_H = 108, ENG_Y = 16, SOL_Y = 144, MID_Y = 80;
constexpr int BAT_X = 192, BAT_Y = 22, BAT_W = 132, BAT_H = 224;
constexpr int LOAD_X = 366, LOAD_Y = 88, LOAD_W = 104, LOAD_H = 92;

struct FlowNow {
  int left = 0;       // the cards on the left, each with a line to the battery: 1, 2 or 3
  bool on[3] = {};    // energy flows along each, top to bottom
  bool right = false, loadOn = false;
} fl;
bool flowMoving = false;  // a dot runs along some line: pulsing()
bool demoNow = false;     // the demo mode: no adding or deleting devices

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

void lineMask(lgfx::LovyanGFX& g, const Flow& f, uint32_t col) {
  for (int r = 0; r < f.h; r++)
    for (int c = 0; c < f.w; c++) {
      uint8_t a = f.a[r * f.w + c];
      if (a > 250) g.drawPixel(f.x + c, f.y + r, col);
      else if (a > 6) g.fillRectAlpha(f.x + c, f.y + r, 1, 1, a, col);
    }
}

void spark(lgfx::LovyanGFX& g, const Flow& f, uint32_t ms, uint32_t period) {
  int i = (int)((ms % period) * FLOW_STEPS / period);
  int x = (f.p[i][0] + 8) >> 4, y = (f.p[i][1] + 8) >> 4;
  g.fillSmoothCircle(x, y, 4, ACC);
  g.fillSmoothCircle(x, y, 3, SPARK);
}

// The lines in the gaps between the cards, and only there: the same pixels whether drawn with the
// whole page or alone between pages, so the running dots can be sent alone. Gives the gaps.
int flowLayer(lgfx::LovyanGFX& g, uint32_t ms, int rects[2][4]) {
  int k = 0;
  auto gap = [&](const Flow& f) {
    g.setClipRect(f.x, f.y, f.w, f.h);
    g.fillRect(f.x, f.y, f.w, f.h, BG);
    rects[k][0] = f.x, rects[k][1] = f.y, rects[k][2] = f.w, rects[k][3] = f.h;
    k++;
  };
  // one card in the middle, two above each other, or three smaller ones: each its own line
  static const Flow* const ONE[1] = {&FLOW_MID};
  static const Flow* const TWO[2] = {&FLOW_ENGINE, &FLOW_SOLAR};
  static const Flow* const THREE[3] = {&FLOW_T3A, &FLOW_T3B, &FLOW_T3C};
  static const uint32_t PERIOD[3] = {1100, 1500, 1300}, OFFSET[3] = {0, 400, 700};
  if (fl.left >= 1 && fl.left <= 3) {
    const Flow* const* f = fl.left == 1 ? ONE : fl.left == 2 ? TWO : THREE;
    gap(*f[0]);
    for (int i = 0; i < fl.left; i++) lineMask(g, *f[i], fl.on[i] ? ACC : EDGE);
    for (int i = 0; i < fl.left; i++)
      if (fl.on[i]) spark(g, *f[i], ms + OFFSET[i], PERIOD[i]);
    g.clearClipRect();
  }
  if (fl.right) {
    gap(FLOW_LOADS);
    lineMask(g, FLOW_LOADS, fl.loadOn ? ACC : EDGE);
    if (fl.loadOn) spark(g, FLOW_LOADS, ms + 200, 1300);
    g.clearClipRect();
  }
  return k;
}

// A card on the left: the engine's chargers, the sun or shore power. l2 empty: l1 may take two lines.
// h: 108, or 80 when there are three (one line under the figure; a fault before the state).
void sourceCard(lgfx::LovyanGFX& g, int y, int h, const Mask& ic, const char* label, const char* num, const char* unit,
                uint32_t ncol, const char* l1, uint32_t c1, const char* l2, uint32_t c2, bool on) {
  const int x = SRC_X, w = SRC_W, tx = x + 12, tw = w - 22;
  card(g, x, y, w, h, on ? ACC : EDGE);
  icon(g, ic, tx, y + 9, INK);
  text(g, &fT, tx + 20, y + 16, label, DIM, textdatum_t::middle_left, w - 42);
  if (h < 100) {
    figure(g, &fV, tx, y + 52, num, unit, ncol, UNIT, tw, 0, 28.0f / 32);
    const bool fault = *l2 && c2 != DIM;
    text(g, &fT, tx, y + 70, fault ? l2 : l1, fault ? c2 : c1, textdatum_t::baseline_left, tw);
    return;
  }
  figure(g, &fV, tx, y + 62, num, unit, ncol, UNIT, tw);
  if (*l2) {
    text(g, &fT, tx, y + 83, l1, c1, textdatum_t::baseline_left, tw);
    text(g, &fT, tx, y + 98, l2, c2, textdatum_t::baseline_left, tw);
  } else if (*l1) {
    wrap(g, &fT, tx, y + 83, l1, c1, tw, 15);
  }
}

void home(lgfx::LovyanGFX& g, const Ui& ui, const scr::Dev* d, int n, const Info& in, uint32_t ms) {
  char t[96], u[64], v[64], l1[96], l2[96];
  // an alarm's strip covers the bottom of the cards: the state of charge's first, then the starter battery's
  const bool socBanner = in.socAlarm && !in.socAlarmAcked, startBanner = in.startAlarm && !in.startAlarmAcked;
  const bool banner = socBanner || startBanner;
  scr::Shunt sh = scr::shunt(d, n);
  scr::Motor m = scr::motor(d, n);
  scr::Solar so = scr::solar(d, n);
  scr::Shore ac = scr::shore(d, n);
  fl = FlowNow();

  // ---- left: what charges: the DC-DC chargers together while the engine runs, the sun, shore power.
  // Each only when there is one (the engine also when there is nothing else, to say how to add it).
  const bool showEng = m.units > 0 || (so.units == 0 && ac.units == 0), showSol = so.units > 0, showAc = ac.units > 0;
  fl.left = showEng + showSol + showAc;
  int slot = 0;
  auto place = [&](int& y, int& h) {  // the next card's place
    static const int Y1[1] = {MID_Y}, Y2[2] = {ENG_Y, SOL_Y}, Y3[3] = {6, 94, 182};
    h = fl.left == 3 ? 80 : SRC_H;
    y = fl.left == 1 ? Y1[0] : fl.left == 2 ? Y2[slot] : Y3[slot];
    return slot++;
  };
  if (showEng) {
    const char* unit = "A";
    uint32_t ncol = INK, c2 = DIM;
    bool engOn = false;
    l1[0] = l2[0] = 0;
    if (!m.units) {
      snprintf(t, sizeof(t), "–"), unit = "", ncol = FAINT;
      snprintf(l1, sizeof(l1), "%s", tr("Not added"));
      snprintf(l2, sizeof(l2), "%s", tr("Add under Menu"));
    } else if (!m.liveUnits) {
      snprintf(t, sizeof(t), "–"), unit = "", ncol = FAINT;
      snprintf(l1, sizeof(l1), "%s", *m.problem ? m.problem : tr("Not heard"));
    } else if (m.engineOff) {
      snprintf(t, sizeof(t), "%s", tr("Off")), unit = "", ncol = FAINT;
      if (m.units > 1) snprintf(l1, sizeof(l1), tr("%d units ready"), m.units);
      else snprintf(l1, sizeof(l1), "%s", tr("Ready"));
      if (*m.problem) snprintf(l2, sizeof(l2), "%s", m.problem), c2 = levelColor(m.level);
    } else {
      if (m.hasA) amps(t, sizeof(t), m.amps);
      else snprintf(t, sizeof(t), "–");
      ncol = m.charging ? INK : FAINT;
      engOn = m.charging && ((m.hasA && m.amps > 0.05) || m.blindCharging);
      if (m.units > 1) snprintf(l1, sizeof(l1), tr("%d units · %s"), m.units, *m.state ? m.state : "–");
      else snprintf(l1, sizeof(l1), "%s", *m.state ? m.state : "–");
      if (*m.problem) {
        snprintf(l2, sizeof(l2), "%s", m.problem), c2 = levelColor(m.level);
      } else if (m.unitN > 1) {  // what each one gives, so the sum above is plain: "21,3 + 20,8 A"
        for (int i = 0; i < m.unitN; i++) {
          amps(u, sizeof(u), m.unitAmps[i]);
          size_t l = strlen(l2);
          snprintf(l2 + l, sizeof(l2) - l, "%s%s", i ? " + " : "", u);
        }
        size_t l = strlen(l2);
        snprintf(l2 + l, sizeof(l2) - l, " A");
      }
    }
    int y, h, k = place(y, h);
    fl.on[k] = engOn;
    sourceCard(g, y, h, ICON_BOLT14, tr("Engine"), t, unit, ncol, l1, DIM, l2, c2, engOn);
    if (m.units) reg(SRC_X, y, SRC_W, h, A_GROUP, G_ENGINE, true);
  }
  if (showSol) {
    const char* unit = "W";
    uint32_t ncol = INK, c2 = DIM;
    bool solOn = false;
    l1[0] = l2[0] = 0;
    if (!so.liveUnits) {
      snprintf(t, sizeof(t), "–"), unit = "", ncol = FAINT;
      snprintf(l1, sizeof(l1), "%s", *so.problem ? so.problem : tr("Not heard"));
    } else {
      if (so.hasW) scr::fmt(t, sizeof(t), true, so.watts, 0, "");
      else snprintf(t, sizeof(t), "–");
      ncol = so.hasW && so.watts >= 1 ? INK : FAINT;
      solOn = so.hasA && so.amps > 0.05;
      if (so.hasA) {
        amps(u, sizeof(u), so.amps);
        snprintf(l1, sizeof(l1), "%s A · %s", u, *so.state ? so.state : "–");
      } else {
        snprintf(l1, sizeof(l1), "%s", *so.state ? so.state : "–");
      }
      if (*so.problem) snprintf(l2, sizeof(l2), "%s", so.problem), c2 = levelColor(so.level);
    }
    int y, h, k = place(y, h);
    fl.on[k] = solOn;
    sourceCard(g, y, h, ICON_SUN14, tr("Solar"), t, unit, ncol, l1, DIM, l2, c2, solOn);
    reg(SRC_X, y, SRC_W, h, A_GROUP, G_SOLAR, true);
  }
  if (showAc) {  // shore power: the chargers' first output, to the service battery
    const char* unit = "A";
    uint32_t ncol = INK, c2 = DIM;
    l1[0] = l2[0] = 0;
    bool acOn = false;
    if (!ac.liveUnits && ac.offUnits == ac.units) {  // its Bluetooth is off without shore power
      snprintf(t, sizeof(t), "%s", tr("Off")), unit = "", ncol = FAINT;
      snprintf(l1, sizeof(l1), "%s", tr("No shore power"));
    } else if (!ac.liveUnits) {
      snprintf(t, sizeof(t), "–"), unit = "", ncol = FAINT;
      snprintf(l1, sizeof(l1), "%s", *ac.problem ? ac.problem : tr("Not heard"));
    } else {
      if (ac.hasA) amps(t, sizeof(t), ac.amps);
      else snprintf(t, sizeof(t), "–");
      ncol = ac.charging ? INK : FAINT;
      acOn = ac.charging && ac.hasA && ac.amps > 0.05;
      snprintf(l1, sizeof(l1), "%s", *ac.state ? ac.state : "–");
      if (*ac.problem) {
        snprintf(l2, sizeof(l2), "%s", ac.problem), c2 = levelColor(ac.level);
      } else if (ac.hasAc) {  // what it takes from the shore
        amps(u, sizeof(u), ac.acA);
        snprintf(l2, sizeof(l2), "AC %s A", u);
      }
    }
    int y, h, k = place(y, h);
    fl.on[k] = acOn;
    sourceCard(g, y, h, ICON_PLUG14, tr("Shore"), t, unit, ncol, l1, DIM, l2, c2, acOn);
    reg(SRC_X, y, SRC_W, h, A_GROUP, G_SHORE, true);
  }

  // ---- the middle: the battery bank from the SmartShunt, filled to its state of charge
  const int bx = BAT_X + 12, br = BAT_X + BAT_W - 12, bw = br - bx;
  int fillTop = BAT_Y + BAT_H;
  if (sh.valid) {
    double s = sh.soc < 0 ? 0 : sh.soc > 100 ? 100 : sh.soc;
    fillTop = BAT_Y + BAT_H - (int)lround((BAT_H - 3) * s / 100) - 2;
  }
  const uint32_t bedge = sh.found ? ACC : EDGE;
  if (fillTop > BAT_Y) {
    g.setClipRect(BAT_X, BAT_Y, BAT_W, fillTop - BAT_Y);
    card(g, BAT_X, BAT_Y, BAT_W, BAT_H, bedge);
  }
  if (fillTop < BAT_Y + BAT_H) {
    g.setClipRect(BAT_X, fillTop, BAT_W, BAT_Y + BAT_H - fillTop);
    card(g, BAT_X, BAT_Y, BAT_W, BAT_H, bedge, FILL);
  }
  g.clearClipRect();
  icon(g, ICON_BATT14, bx, BAT_Y + 9, INK);
  text(g, &fT, bx + 20, BAT_Y + 16, tr("Battery"), INK, textdatum_t::middle_left, bw - 20);
  if (!sh.found) {
    figure(g, &fV, bx, 92, "–", "", FAINT, FILL_UNIT, bw);
    wrap(g, &fT, bx, 116, tr("No SmartShunt"), DIM, bw, 15);
    wrap(g, &fT, bx, 146, tr("Add it under Menu"), DIM, bw, 15);
  } else {
    if (sh.valid) snprintf(t, sizeof(t), "%ld", lround(sh.soc));
    else snprintf(t, sizeof(t), "–");
    figure(g, &fB, bx - 1, 97, t, "%", !sh.valid ? FAINT : in.socAlarm || sh.soc < 15 ? BAD : INK, FILL_UNIT, bw + 2);
    if (sh.hasA) {
      BatMode bm = batteryMode(sh.amps, ui.idleTenths / 10.0);
      const char* word = bm == BM_CHARGING ? tr("Charging") : bm == BM_DISCHARGING ? tr("Discharging") : tr("Idle");
      text(g, &fTB, bx, 120, word, bm == BM_CHARGING ? CHG : bm == BM_DISCHARGING ? DIS : DIM,
           textdatum_t::baseline_left, bw);
    }
    // under it: the alarm, a note from the SmartShunt, or the time to go while discharging
    if (in.socAlarm && !socBanner) {
      snprintf(t, sizeof(t), tr("Alarm: under %u %%"), (unsigned)ui.alarmSoc);
      wrap(g, &fT, bx, 136, t, BAD, bw, 15);
    } else if (*sh.note) {
      wrap(g, &fT, bx, 136, sh.note, levelColor(sh.level), bw, 15);
    } else if (sh.hasTtg && batMode == BM_DISCHARGING) {  // the SmartShunt only knows it while discharging
      duration(u, sizeof(u), scr::ttgRounded(in.ttgCalmOk ? in.ttgCalm : sh.ttg));
      snprintf(t, sizeof(t), tr("%s left"), u);
      text(g, &fT, bx, 136, t, INK, textdatum_t::baseline_left, bw);
    }
    // at the bottom: voltage and current, what is used since full, and the starter battery when the
    // SmartShunt's aux input measures it
    const int yVa = sh.hasStarter ? 190 : 216, yAh = yVa + 18;
    if (sh.hasV || sh.hasA) {
      scr::fmt(u, sizeof(u), sh.hasV, sh.volts, 2, "");
      if (sh.hasA) amps(v, sizeof(v), sh.amps);
      else snprintf(v, sizeof(v), "–");
      const Piece p[] = {{u, INK}, {"V", FILL_UNIT}, {" · ", INK}, {v, INK}, {"A", FILL_UNIT}};
      const Piece q[] = {{u, INK}, {"V", FILL_UNIT}, {"·", INK}, {v, INK}, {"A", FILL_UNIT}};
      snprintf(t, sizeof(t), "%sV · %sA", u, v);
      if (width(g, &fT, t) <= bw) pieces(g, &fT, bx, yVa, p, 5);
      else pieces(g, &fT, bx, yVa, q, 5);
    }
    if (sh.hasAh) {
      scr::fmt(u, sizeof(u), true, sh.ah, fabs(sh.ah) < 999.5 ? 1 : 0, "");
      const Piece p[] = {{u, INK}, {"Ah", FILL_UNIT}};
      pieces(g, &fT, BAT_X + BAT_W / 2, yAh, p, 2, 1);
    }
    if (sh.hasStarter) {
      g.drawFastHLine(bx, 217, bw, FILL_LINE);
      const uint32_t sc = in.startAlarm ? BAD : INK;  // under its alarm's level
      text(g, &fT, bx, 234, tr("Starter"), sc, textdatum_t::baseline_left, bw - 50);
      scr::fmt(u, sizeof(u), true, sh.starterV, 2, "");
      const Piece p[] = {{u, sc}, {"V", in.startAlarm ? BAD : FILL_UNIT}};
      pieces(g, &fT, br, 234, p, 2, 2);
    }
  }
  // tap the battery: the SmartShunt and the batteries (the voice is on the SmartShunt's page)
  if (groupCount(d, n, G_BATTERY)) reg(BAT_X, BAT_Y, BAT_W, BAT_H, A_GROUP, G_BATTERY, true);

  // ---- right: what the boat uses, worked out as what charges minus what goes into the battery. A
  // charger that is not measured (shore power) would make it too low, or below zero: then it is not
  // shown. The Orion-Tr takes from the battery, so it counts here by itself.
  if (sh.found) {
    fl.right = true;
    bool known = sh.hasA;
    if (m.units && !m.liveUnits) known = false;
    if (so.units && !so.liveUnits) known = false;
    if (ac.units && !ac.liveUnits && ac.offUnits < ac.units) known = false;  // off without shore power is 0
    double eng = m.liveUnits && !m.engineOff && m.hasA ? m.amps : 0, sol = so.liveUnits && so.hasA ? so.amps : 0;
    double sp = ac.liveUnits && ac.hasA ? ac.amps : 0;
    double la = eng + sol + sp - sh.amps;
    if (la < -0.5) known = false;
    if (la < 0) la = 0;
    fl.loadOn = known && la > 0.3;
    card(g, LOAD_X, LOAD_Y, LOAD_W, LOAD_H, fl.loadOn ? ACC : EDGE);
    const int lx = LOAD_X + 12, lw = LOAD_W - 22;
    icon(g, ICON_BULB14, lx, LOAD_Y + 9, INK);
    text(g, &fT, lx + 19, LOAD_Y + 16, tr("Loads"), DIM, textdatum_t::middle_left, LOAD_X + LOAD_W - 2 - lx - 19);
    if (known) {
      amps(t, sizeof(t), la);
      figure(g, &fV, lx, LOAD_Y + 54, t, "A", INK, UNIT, lw, 0, 30.0f / 32);
      if (sh.hasV) {
        scr::fmt(u, sizeof(u), true, la * sh.volts, 0, "W");
        text(g, &fT, lx, LOAD_Y + 75, u, DIM, textdatum_t::baseline_left, lw);
      }
    } else {
      figure(g, &fV, lx, LOAD_Y + 54, "–", "", FAINT, UNIT, lw, 0, 30.0f / 32);
    }
    if (groupCount(d, n, G_LOADS)) reg(LOAD_X, LOAD_Y, LOAD_W, LOAD_H, A_GROUP, G_LOADS, true);  // the Orion-Tr …
  }

  int rects[2][4];
  flowLayer(g, ms, rects);
  flowMoving = fl.on[0] || fl.on[1] || fl.on[2] || fl.loadOn;

  // the low state of charge alarm, until a tap silences it
  if (banner) {
    g.fillSmoothRoundRect(10, CH - 44, W - 20, 38, 6, BAD);
    if (socBanner) {
      snprintf(t, sizeof(t), tr("Battery under %u %% · tap to silence"), (unsigned)ui.alarmSoc);
    } else {
      scr::fmt(u, sizeof(u), true, ui.startTenths / 10.0, 1, "V");
      snprintf(t, sizeof(t), tr("Starter battery under %s · tap to silence"), u);
    }
    text(g, &fSM, W / 2, CH - 24, t, onFill(), textdatum_t::middle_center, W - 44);
    reg(10, CH - 44, W - 20, 38, A_SAY);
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

// One quantity over 24 h, 7 or 30 days in the box x0..x1, y0..y1 on a card, with its scale at the
// left and the time under it; bare: no scale, grid or engine shade (the solar page's small one).
// False when there is nothing saved yet. hs holds the figures for the line under it.
bool graph(lgfx::LovyanGFX& g, uint8_t q, uint8_t range, int x0, int x1, int y0, int y1, const Info& in,
           bool bare = false) {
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
  float step = q == hist::Q_SOC ? 50 : niceStep(hi - lo);
  if (q != hist::Q_SOC && (hi - lo) / step > 4) step *= 2;
  lo = floorf(lo / step) * step, hi = ceilf(hi / step) * step;
  auto Y = [&](float val) { return y1 - (int)lroundf((val - lo) / (hi - lo) * (y1 - y0)); };
  // when the engine charged: a pale green behind
  if (!bare && q != hist::Q_PV) {
    for (int i = 0, last = -100; i < hs.cols; i++)
      if (hs.charging[i]) {
        for (int k = i - last <= 12 ? last + 1 : i; k <= i; k++) g.drawFastVLine(x0 + k, y0, y1 - y0, OK_SOFT);
        last = i;
      }
  }
  // grid and scale
  if (!bare)
    for (int k = 0; k <= 12 && step > 0; k++) {  // (a count, so odd figures can never keep it going)
      float gv = lo + k * step;
      if (gv > hi + step / 2) break;
      int y = Y(gv);
      g.drawFastHLine(x0, y, cols, fabsf(gv) < step / 100 && lo < 0 ? EDGE : GRID);
      scr::fmt(u, sizeof(u), true, gv, step < 1 ? 1 : 0, "");
      text(g, &fT, x0 - 6, y, u, DIM, textdatum_t::middle_right);
    }
  // the values: an area under a line, like VRM; gaps are left open
  uint32_t line = ACC, area = ACC_SOFT;
  if (q == hist::Q_ENG) line = OK, area = mix(CARD, OK, 0.3f);
  if (q == hist::Q_PV) line = SUN, area = SUN_SOFT;
  int base = q == hist::Q_A ? Y(0) : y1;
  uint32_t band = mix(CARD, line, 0.22f);
  int px = -1, py = 0, px2 = -1, py2 = 0;
  float pv = 0;
  auto column = [&](int x, float val) {  // the area under one column
    int y = Y(val);
    uint32_t c = area;
    if (q == hist::Q_A) c = val >= 0 ? mix(CARD, OK, 0.3f) : mix(CARD, WARN, 0.3f);
    if (y < base) g.drawFastVLine(x, y, base - y, c);
    else if (y > base) g.drawFastVLine(x, base, y - base, c);
  };
  for (int i = 0; i < hs.cols; i++) {
    int x = x0 + i;
    if (hs.has[i]) {
      int y = Y(hs.avg[i]);
      if (!bare && q != hist::Q_SOC && hs.hi[i] > hs.lo[i])  // the lowest and highest second: no peak is lost
        g.drawFastVLine(x, Y(hs.hi[i]), Y(hs.lo[i]) - Y(hs.hi[i]) + 1, band);
      if (q != hist::Q_V) {
        // between two records the area goes on, straight from one to the next
        int from = px >= 0 && x - px <= 12 ? px + 1 : x;
        for (int k = from; k <= x; k++) column(k, k == x ? hs.avg[i] : pv + (hs.avg[i] - pv) * (k - px) / (x - px));
      }
      if (px >= 0 && x - px <= 12) {  // two pixels wide, as in the design
        g.drawLine(px, py, x, y, line);
        g.drawLine(px, py - 1, x, y - 1, line);
      } else {
        g.drawFastVLine(x, y - 1, 2, line);
      }
      px = x, py = y, pv = hs.avg[i];
    }
    if (q == hist::Q_V && hs.has2[i]) {  // the starter battery, thinner and grey
      int y = Y(hs.avg2[i]);
      if (px2 >= 0 && x - px2 <= 12) g.drawLine(px2, py2, x, y, UNIT);
      px2 = x, py2 = y;
    }
  }
  // the time: how long ago at the left, now at the right
  snprintf(t, sizeof(t), tr("%s ago"), RN[range]);
  text(g, &fT, x0, y1 + 5, t, DIM, textdatum_t::top_left);
  text(g, &fT, x1, y1 + 5, tr("now"), DIM, textdatum_t::top_right);
  return true;
}

void history(lgfx::LovyanGFX& g, const Ui& ui, const Info& in, bool sun) {
  char t[96], u[32], v[32];
  // what to show, and over how long: two groups of choices, Solar only while a solar charger is
  // added. Each as wide as its word needs; narrower, and then the small font, if they do not fit.
  static const char* const QN[hist::Q_COUNT] = {"SoC", "V", "A", "Engine", "Solar"};
  static const char* const RN[3] = {"24 h", "7 d", "30 d"};
  const int nq = sun ? 5 : 4, room = W - 20 - 10 - 12;
  const char* lq[5];
  const char* lr[3];
  for (int i = 0; i < nq; i++) lq[i] = tr(QN[i]);
  for (int i = 0; i < 3; i++) lr[i] = tr(RN[i]);
  int wq[5], wr[3];
  const lgfx::IFont* f = &fS;
  for (int pass = 0; pass < 4; pass++) {
    f = pass < 3 ? &fS : &fT;
    int pad = pass == 0 ? 22 : pass == 1 ? 16 : 12, need = 0;
    for (int i = 0; i < nq; i++) need += wq[i] = width(g, f, lq[i]) + pad;
    for (int i = 0; i < 3; i++) need += wr[i] = width(g, f, lr[i]) + pad;
    if (need <= room) break;
  }
  segmented(g, 10, 10, 38, lq, wq, nq, ui.histQ, A_HIST_Q, f);
  int w2 = 6 + wr[0] + wr[1] + wr[2];
  segmented(g, W - 10 - w2, 10, 38, lr, wr, 3, ui.histRange, A_HIST_RANGE, f);

  card(g, 10, 56, W - 20, 200, EDGE);
  const int y1 = 198;
  if (!graph(g, ui.histQ, ui.histRange, 58, W - 26, 70, y1, in)) {
    text(g, &fSM, W / 2, 140, tr("No history yet"), DIM, textdatum_t::middle_center);
    text(g, &fT, W / 2, 166, tr("A point is saved every 5 minutes."), DIM, textdatum_t::middle_center, W - 60);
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
  text(g, width(g, &fS, t) <= W - 44 ? &fS : &fT, W / 2, 242, t, INK, textdatum_t::baseline_center, W - 44);
}

// ------------------------------------------------------------- solar ----

// The solar chargers together: what they give now and today on the left, each charger at the
// bottom, the last 24 hours on the right. A tap on the graph opens it on the history page.
void solarPage(lgfx::LovyanGFX& g, const scr::Dev* d, int n, const Info& in) {
  char t[96], u[32], v[32];
  scr::Solar so = scr::solar(d, n);
  const int lx = 22, lr = 174, lw = lr - lx;
  const bool on = so.liveUnits && so.hasW && so.watts >= 1;
  card(g, 10, 12, 176, 244, on ? ACC : EDGE);
  icon(g, ICON_SUN14, lx, 21, INK);
  if (so.units > 1) snprintf(t, sizeof(t), tr("Solar · %d chargers"), so.units);
  else snprintf(t, sizeof(t), "%s", tr("Solar"));
  text(g, &fT, lx + 20, 28, t, DIM, textdatum_t::middle_left, lw - 20);
  if (!so.liveUnits) {
    figure(g, &fB, lx - 1, 84, "–", "", FAINT, UNIT, lw);
  } else {
    if (so.hasW) scr::fmt(t, sizeof(t), true, so.watts, 0, "");
    else snprintf(t, sizeof(t), "–");
    figure(g, &fB, lx - 1, 84, t, "W", on ? INK : FAINT, UNIT, lw);
    if (*so.state) {
      g.fillSmoothCircle(lx + 4, 103, 4, so.charging ? OK : FAINT);
      text(g, &fTB, lx + 14, 108, so.state, so.charging ? OK : DIM, textdatum_t::baseline_left, lw - 14);
    }
  }
  g.drawFastHLine(lx, 120, lw, GRID);
  if (so.liveUnits) {
    if (so.hasA) {
      amps(u, sizeof(u), so.amps);
      snprintf(v, sizeof(v), "%s A", u);
      text(g, &fT, lx, 142, tr("To battery"), DIM, textdatum_t::baseline_left, lw - 60);
      text(g, &fT, lr, 142, v, INK, textdatum_t::baseline_right);
    }
    if (so.hasYield) {
      energy(u, sizeof(u), so.yieldKWh * 1000);
      text(g, &fT, lx, 163, tr("Today"), DIM, textdatum_t::baseline_left, lw - 70);
      text(g, &fT, lr, 163, u, INK, textdatum_t::baseline_right);
    }
  }
  // at the bottom: a fault, or each charger with what it gives now
  if (*so.problem) {
    wrap(g, &fT, lx, 222, so.problem, levelColor(so.level), lw, 16);
  } else if (so.units > 1) {
    const scr::Dev* list[3];
    int k = 0;
    for (int i = 0; i < n && k < 3; i++)
      if (d[i].rt == vble::REC_SOLAR) list[k++] = &d[i];
    for (int i = 0; i < k; i++) {
      int y = 244 - 20 * (k - 1 - i);
      double w;
      bool has = scr::live(*list[i]) && scr::get(*list[i], "/Yield/Power", w);
      scr::fmt(u, sizeof(u), has, has ? w : 0, 0, "W");
      int uw = width(g, &fT, u);
      text(g, &fT, lx, y, list[i]->name, DIM, textdatum_t::baseline_left, lw - uw - 8);
      text(g, &fT, lr, y, u, INK, textdatum_t::baseline_right);
    }
  }

  // the last 24 hours from the history
  const int gx0 = 209, gx1 = 457, gy0 = 44, gy1 = 188;
  card(g, 196, 12, 274, 244, EDGE);
  text(g, &fT, gx0, 28, tr("Last 24 h"), DIM, textdatum_t::middle_left);
  text(g, &fT, gx1, 28, "W", DIM, textdatum_t::middle_right);
  if (graph(g, hist::Q_PV, 0, gx0, gx1, gy0, gy1, in, true)) {
    energy(u, sizeof(u), hs.pvWh);
    scr::fmt(v, sizeof(v), true, hs.pvPeak, 0, "W");
    snprintf(t, sizeof(t), tr("%s · peak %s"), u, v);
    text(g, &fS, (gx0 + gx1) / 2, 244, t, INK, textdatum_t::baseline_center, gx1 - gx0);
  } else {
    text(g, &fT, (gx0 + gx1) / 2, 120, tr("No history yet"), DIM, textdatum_t::middle_center, gx1 - gx0);
  }
  reg(196, 12, 274, 244, A_SOLAR_GRAPH, 0, true);
}

// ------------------------------------------------------------- menu ----

// ‹ Back and the title; gives where the title ends at the right
void header(lgfx::LovyanGFX& g, const char* title, int right = W - 10, bool back = true) {
  int x = 10;
  if (back) {
    char b[40];
    snprintf(b, sizeof(b), "%s", tr("‹ Back"));
    int bw = width(g, &fSM, b) + 26;
    if (bw < 72) bw = 72;
    button(g, 10, 10, bw, 32, b, A_BACK);
    x = 10 + bw + 10;
  }
  text(g, &fH2, x, 27, title, INK, textdatum_t::middle_left, right - x - 10);
}

// Up and down at x, when the list does not fit; gives where they begin. A list that got shorter
// while it was scrolled (a device deleted on the web page, a new search with fewer found) is
// scrolled back, so it never shows an empty page.
int listArrows(lgfx::LovyanGFX& g, Ui& ui, int total, int rows, int right) {
  if (ui.scroll > total - rows) ui.scroll = total - rows;
  if (ui.scroll < 0) ui.scroll = 0;
  if (total <= rows) return right;
  iconButton(g, right - 32, 10, 32, 32, ICON_DOWN12, A_DOWN, ui.scroll + rows < total);
  iconButton(g, right - 72, 10, 32, 32, ICON_UP12, A_UP, ui.scroll > 0);
  return right - 72;
}

void dot(lgfx::LovyanGFX& g, int x, int y, uint32_t c) { g.fillSmoothCircle(x, y, 4, c); }

// A dark note over the page, as "Restarting …"
void toast(lgfx::LovyanGFX& g, const char* msg, int y, int h) {
  g.fillSmoothRoundRect(40, y, W - 80, h, 8, INK);
  text(g, &fSM, W / 2, y + h / 2 + 1, msg, CARD, textdatum_t::middle_center, W - 100);
}

// Every device with its state and values, like the Cerbo's device list
void menuList(lgfx::LovyanGFX& g, Ui& ui, const scr::Dev* d, int n, const Info& in) {
  const int top = 52, rowH = 38, step = 44, rows = (CH - top + step - rowH) / step;
  if (ui.group) {  // from a card on the overview: only its devices, and back to the overview
    int idx[24], k = 0;
    for (int i = 0; i < n && k < 24; i++)
      if (inGroup(d[i], ui.group)) idx[k++] = i;
    int right = listArrows(g, ui, k, rows, W - 10);
    header(g, groupTitle(ui.group), right);
    for (int r = 0; r < rows && ui.scroll + r < k; r++) {
      int i = idx[ui.scroll + r], y = top + r * step;
      scr::Summary s = scr::summary(d[i]);
      card(g, 10, y, W - 20, rowH, CARD);
      dot(g, 26, y + rowH / 2, levelColor(s.level, OK));
      const uint32_t hc = s.level >= scr::L_WARN ? levelColor(s.level) : INK;
      int hw = width(g, &fS, s.head);
      text(g, &fS, W - 36, y + rowH / 2 + 1, s.head, hc, textdatum_t::middle_right, 150);
      if (hw > 150) hw = 150;
      text(g, &fS, W - 22, y + rowH / 2, "›", FAINT, textdatum_t::middle_center);
      text(g, &fSM, 41, y + 17, d[i].name, INK, textdatum_t::baseline_left, W - 36 - hw - 12 - 41);
      text(g, &fT, 41, y + 32, s.line, s.level >= scr::L_WARN ? levelColor(s.level) : DIM, textdatum_t::baseline_left,
           W - 36 - hw - 12 - 41);
      reg(10, y, W - 20, rowH, A_DEV, i, true);
    }
    return;
  }
  int bs = width(g, &fSM, tr("Settings")) + 28, ba = width(g, &fSM, tr("+ Add")) + 28;
  if (bs < 84) bs = 84;
  if (ba < 66) ba = 66;
  const int xs = W - 10 - bs, xa = xs - 8 - ba;
  button(g, xs, 10, bs, 32, tr("Settings"), A_SETTINGS);
  button(g, xa, 10, ba, 32, tr("+ Add"), A_ADD, 0, B_MAIN, nullptr, !demoNow);
  int right = listArrows(g, ui, n, rows, xa - 8);
  int tw = width(g, &fH2, tr("Devices"));
  text(g, &fH2, 10, 27, tr("Devices"), INK, textdatum_t::middle_left, right - 20);
  if (n && 10 + tw + 8 + 20 < right - 8) {
    char c[8];
    snprintf(c, sizeof(c), "%d", n);
    text(g, &fS, 10 + tw + 8, 28, c, DIM, textdatum_t::middle_left);
  }
  if (!n && in.sd == 2 && in.sdDevices > 0) {
    // a new display with the old one's card: everything back in one tap
    char t[96], ago[24];
    card(g, 10, top, W - 20, 130, ACC);
    text(g, &fSM, 24, top + 28, tr("Backup found on the SD card"), INK, textdatum_t::baseline_left, W - 48);
    if (in.unixNow && in.sdSaved && in.unixNow >= in.sdSaved) {
      agoText(ago, sizeof(ago), in.unixNow - in.sdSaved);
      snprintf(t, sizeof(t), tr("%d devices and the settings · saved %s"), in.sdDevices, ago);
    } else {
      snprintf(t, sizeof(t), tr("%d devices and the settings"), in.sdDevices);
    }
    text(g, &fT, 24, top + 48, t, DIM, textdatum_t::baseline_left, W - 48);
    const char* rl = tr("Restore");
    int rw = width(g, &fSM, rl) + 44;
    button(g, 24, top + 66, rw < 120 ? 120 : rw, 40, rl, A_BK_RESTORE, 0, B_MAIN);
    text(g, &fT, 24, top + 160, tr("Or tap + Add to add the devices one by one."), DIM, textdatum_t::baseline_left, W - 48);
    if (*ui.msg) toast(g, ui.msg, CH - 50, 40);
    return;
  }
  if (!n) {
    card(g, 10, top, W - 20, 110, CARD);
    text(g, &fSM, W / 2, top + 40, tr("No devices yet"), DIM, textdatum_t::middle_center);
    text(g, &fT, W / 2, top + 66, tr("Tap + Add"), DIM, textdatum_t::middle_center, W - 40);
  }
  for (int r = 0; r < rows && ui.scroll + r < n; r++) {
    int i = ui.scroll + r, y = top + r * step;
    scr::Summary s = scr::summary(d[i]);
    card(g, 10, y, W - 20, rowH, CARD);
    dot(g, 26, y + rowH / 2, levelColor(s.level, OK));
    const uint32_t hc = s.level >= scr::L_WARN ? levelColor(s.level) : INK;
    int hw = width(g, &fS, s.head);
    text(g, &fS, W - 36, y + rowH / 2 + 1, s.head, hc, textdatum_t::middle_right, 150);
    if (hw > 150) hw = 150;
    text(g, &fS, W - 22, y + rowH / 2, "›", FAINT, textdatum_t::middle_center);
    text(g, &fSM, 41, y + 17, d[i].name, INK, textdatum_t::baseline_left, W - 36 - hw - 12 - 41);
    text(g, &fT, 41, y + 32, s.line, s.level >= scr::L_WARN ? levelColor(s.level) : DIM, textdatum_t::baseline_left,
         W - 36 - hw - 12 - 41);
    reg(10, y, W - 20, rowH, A_DEV, i, true);
  }
  if (*ui.msg) toast(g, ui.msg, CH - 50, 40);
}

// The values of one device in cells, as on its page
struct Cell { const char* k; char v[32]; const char* u; uint32_t c; };
int cells(const scr::Dev& x, const scr::Summary& s, Cell* out) {
  int k = 0;
  double v;
  auto add = [&](const char* label, const char* path, int dec, const char* unit, bool sign = false) {
    if (k >= 6 || !scr::get(x, path, v)) return;
    Cell& c = out[k++];
    c.k = tr(label), c.u = unit, c.c = INK;
    char num[28];
    scr::fmt(num, sizeof(num), true, v, dec, "");
    if (sign && v >= 0.5 * pow(10, -dec)) snprintf(c.v, sizeof(c.v), "+%s", num), c.c = OK;
    else snprintf(c.v, sizeof(c.v), "%s", num);
  };
  auto put = [&](const char* label, const char* val, uint32_t col) {
    if (k >= 6) return;
    Cell& c = out[k++];
    c.k = tr(label), c.u = "", c.c = col;
    snprintf(c.v, sizeof(c.v), "%s", val);
  };
  const uint32_t sc = levelColor(s.level, INK);
  switch (x.rt) {
    case vble::REC_BATTERY_MONITOR: {
      add("State of charge", "/Soc", 0, "%");
      add("Voltage", "/Dc/0/Voltage", 2, "V");
      add("Current", "/Dc/0/Current", 1, "A", true);
      add("Consumed", "/ConsumedAmphours", 1, "Ah");
      char t[32];
      if (scr::get(x, "/TimeToGo", v)) duration(t, sizeof(t), scr::ttgRounded(v));
      else snprintf(t, sizeof(t), "—");
      put("Time to go", t, INK);
      int before = k;
      add("Starter battery", "/Dc/1/Voltage", 2, "V");
      if (k == before) add("Temperature", "/Dc/0/Temperature", 0, "°C");
      if (k == before) add("Midpoint", "/Dc/0/MidVoltageDeviation", 1, "%");
      if (k == before) put("State", s.head, sc);
      break;
    }
    case vble::REC_ORION_XS:
      put("State", s.head, sc);
      add("Output", "/Dc/0/Voltage", 2, "V");
      add("Current", "/Dc/0/Current", 1, "A");
      add("Input", "/Dc/In/V", 2, "V");
      add("Input current", "/Dc/In/I", 1, "A");
      break;
    case vble::REC_DCDC:
      put("State", s.head, sc);
      add("Input", "/Dc/In/V", 2, "V");
      add("Output", "/Dc/0/Voltage", 2, "V");
      break;
    case vble::REC_AC_CHARGER:
      put("State", s.head, sc);
      add("Voltage", "/Dc/0/Voltage", 2, "V");
      add("Current", "/Dc/0/Current", 1, "A");
      add("AC current", "/Ac/In/L1/I", 1, "A");
      add("Temperature", "/Dc/0/Temperature", 0, "°C");
      add("Output 2", "/Dc/1/Voltage", 2, "V");
      break;
    case vble::REC_SOLAR:
      put("State", s.head, sc);
      add("PV power", "/Yield/Power", 0, "W");
      add("Voltage", "/Dc/0/Voltage", 2, "V");
      add("Current", "/Dc/0/Current", 1, "A");
      add("Today", "/History/Daily/0/Yield", 2, "kWh");
      add("Load", "/Load/I", 1, "A");
      break;
    case 0:
      put("State", s.head, sc);
      break;
    default:  // batteries, chargers, inverters, meters: what they send
      put("State", s.head, sc);
      add("State of charge", "/Soc", 0, "%");
      add("Voltage", "/Dc/0/Voltage", 2, "V");
      add("Current", "/Dc/0/Current", 1, "A", true);
      add("Temperature", "/Dc/0/Temperature", 0, "°C");
      add("Consumed", "/ConsumedAmphours", 1, "Ah");
      add("AC output", "/Ac/Out/L1/V", 0, "V");
      add("AC current", "/Ac/Out/L1/I", 1, "A");
      add("AC power", "/Ac/Out/L1/S", 0, "VA");
      add("AC input", "/Ac/In/L1/I", 1, "A");
      add("Starter battery", "/Dc/1/Voltage", 2, "V");
      add("Lowest cell", "/System/MinCellVoltage", 2, "V");  // Smart Lithium
      add("Highest cell", "/System/MaxCellVoltage", 2, "V");
      break;
  }
  return k;
}

// A DC-DC charger: the service battery (from the engine, part of Engine on the overview), or another
void chargesRow(lgfx::LovyanGFX& g, const scr::Dev& x, int y) {
  card(g, 10, y, W - 20, 52, CARD);
  text(g, &fS, 22, y + 27, tr("Charges"), INK, textdatum_t::middle_left, 130);
  const char* lb[2] = {tr("Service battery"), tr("Another battery")};
  const int sw = (W - 20 - 160 - 6) / 2;
  int ws[2] = {sw, sw};
  bool fits = width(g, &fS, lb[0]) <= sw - 8 && width(g, &fS, lb[1]) <= sw - 8;
  segmented(g, W - 10 - 6 - 2 * sw - 8, y + 8, 36, lb, ws, 2, x.charges == scr::CH_OTHER ? 1 : 0, A_CHARGES,
            fits ? &fS : &fT);  // arg: scr::CH_SERVICE, scr::CH_OTHER
  if (demoNow) nb -= 2;  // the demo's made-up devices: shown, not changed
}

void menuDevice(lgfx::LovyanGFX& g, Ui& ui, const scr::Dev* d, int n, const Info& in) {
  if (ui.sel < 0 || ui.sel >= n) {  // it went (deleted, the demo ended): the list in its place
    ui.view = V_LIST;
    ui.armed = false;
    menuList(g, ui, d, n, in);
    return;
  }
  const scr::Dev& x = d[ui.sel];
  char t[96], ago[32];
  scr::Summary s = scr::summary(x);
  // Delete at the right of the header; pressed once it asks again, in red
  int right = W - 10;
  if (!demoNow) {  // a made-up device cannot be deleted or replaced
    const char* dl = tr(ui.armed ? "Tap again to delete" : "Delete");
    int dw = width(g, &fSM, dl) + 28;
    button(g, W - 10 - dw, 10, dw, 32, dl, A_DELETE, 0, ui.armed ? B_ALERT : B_DANGER);
    right = W - 10 - dw - 8;
    // a broken unit changed for a new one of the same kind: the new one takes its place
    if (!ui.armed) {
      const char* rl = tr("Replace");
      int rw = width(g, &fSM, rl) + 28;
      button(g, right - rw, 10, rw, 32, rl, A_SWAP, 0, B_SOFT);
      right -= rw + 8;
    }
  }
  // the SmartShunt's page: tap the speaker to hear the battery's status
  if (x.rt == vble::REC_BATTERY_MONITOR && in.voiceOk && ui.voice) {
    iconButton(g, right - 40, 10, 40, 32, ICON_SPEAKER16, A_SAY, true);
    right -= 48;
  }
  header(g, x.name, right);
  // the values in cells, three to a row
  Cell c[6];
  int k = cells(x, s, c);
  const int cw = 148, ch = 56, gap = 8;
  for (int i = 0; i < k; i++) {
    int cx = 10 + (i % 3) * (cw + gap), cy = 52 + (i / 3) * (ch + gap);
    card(g, cx, cy, cw, ch, CARD);
    text(g, &fT, cx + 10, cy + 15, c[i].k, DIM, textdatum_t::middle_left, cw - 20);
    int vw = width(g, &fR, c[i].v);
    if (vw > cw - 20) {
      text(g, &fS, cx + 10, cy + 42, c[i].v, c[i].c, textdatum_t::baseline_left, cw - 20);
    } else {
      text(g, &fR, cx + 10, cy + 43, c[i].v, c[i].c, textdatum_t::baseline_left);
      if (*c[i].u) text(g, &fT, cx + 10 + vw + 1, cy + 43, c[i].u, UNIT, textdatum_t::baseline_left);
    }
  }
  int y = 52 + ((k + 2) / 3) * (ch + gap);
  // how it is heard
  uint32_t sec = x.heard / 1000;
  if (x.heard != scr::NEVER) {
    if (x.heard < 10000) scr::fmt(ago, sizeof(ago), true, x.heard / 1000.0, 1, "s");
    else if (sec < 90) snprintf(ago, sizeof(ago), "%u s", (unsigned)sec);
    else snprintf(ago, sizeof(ago), "%u min", (unsigned)((sec + 30) / 60));
  }
  if (x.rt == vble::REC_DCDC) {  // what a DC-DC charger charges: the service battery from the engine, or another
    chargesRow(g, x, y);
    wrap(g, &fT, 12, y + 74,
         tr(x.charges == scr::CH_OTHER
                ? "It charges another battery, such as the bow thruster's. If it takes from the service battery, the SmartShunt measures it as part of Loads."
                : "It charges the service battery from the engine, like the Orion XS. It sends no current, so Engine and Loads show less while it charges."),
         DIM, W - 24, 15);
  } else if (x.rt == vble::REC_ORION_XS || x.rt == vble::REC_AC_CHARGER) {
    chargesRow(g, x, y);
  } else if (x.rt == vble::REC_BATTERY_MONITOR) {
    // the overview says the battery is idle while the current, either way, is below this; a beep and
    // the voice under this state of charge; and, when the aux input measures the starter battery,
    // under this voltage
    double sv;
    const bool start = scr::get(x, "/Dc/1/Voltage", sv);
    const int nc = start ? 3 : 2, bw = (W - 20 - (nc - 1) * gap) / nc;
    for (int j = 0; j < nc; j++) {
      int bx = 10 + j * (bw + gap);
      card(g, bx, y, bw, 54, CARD);
      if (j == 0) scr::fmt(t, sizeof(t), true, ui.idleTenths / 10.0, 1, "A");
      else if (j == 1 && ui.alarmSoc) snprintf(t, sizeof(t), "%u %%", (unsigned)ui.alarmSoc);
      else if (j == 2 && ui.startTenths) scr::fmt(t, sizeof(t), true, ui.startTenths / 10.0, 1, "V");
      else snprintf(t, sizeof(t), "%s", tr("Off"));
      const char* lbl = tr(j == 0 ? "Idle below" : j == 1 ? "Alarm below" : "Starter alarm below");
      const Act dn = j == 0 ? A_IDLE_DN : j == 1 ? A_ALARM_DN : A_START_DN, up = j == 0 ? A_IDLE_UP : j == 1 ? A_ALARM_UP : A_START_UP;
      if (nc == 2) {  // side by side: the name, then − value +
        const int sw = 32 + 58 + 32;
        text(g, &fT, bx + 10, y + 27, lbl, DIM, textdatum_t::middle_left, bw - sw - 24);
        stepper(g, bx + bw - 8 - sw, y + 11, t, dn, up, 58);
      } else {  // three: the name over − value +
        text(g, &fT, bx + 10, y + 14, lbl, DIM, textdatum_t::middle_left, bw - 20);
        stepper(g, bx + 6, y + 23, t, dn, up, bw - 12 - 56, 28);
      }
    }
  } else if (*s.line && (s.level != scr::L_OK || k <= 1)) {  // a message; the values are in the cells
    wrap(g, &fS, 14, y + 18, s.line, s.level >= scr::L_WARN ? levelColor(s.level) : DIM, W - 28, 20);
  }
  // how it is heard, and what it is
  if (x.heard == scr::NEVER) snprintf(t, sizeof(t), "%s", tr("Not heard since start"));
  else snprintf(t, sizeof(t), tr("Signal %d dBm · heard %s ago"), x.rssi, ago);
  const char* tn = typeName(x.rt);
  int tw = width(g, &fT, tn);
  text(g, &fT, 12, 252, t, x.heard == scr::NEVER || x.rssi < -88 ? WARN : DIM, textdatum_t::baseline_left,
       W - 24 - tw - 12);
  text(g, &fT, W - 12, 252, tn, DIM, textdatum_t::baseline_right);
  if (*ui.msg) toast(g, ui.msg, CH - 50, 40);  // e.g. "SmartShunt replaced"
}

void menuSettings(lgfx::LovyanGFX& g, const Ui& ui, const Info& in) {
  char t[96], v[32];
  // the demo mode: made-up devices and history, to show the display without a boat
  const char* dl = tr(in.demo ? "End demo" : "Demo");
  int dw = width(g, &fSM, dl) + 28;
  if (dw < 68) dw = 68;
  button(g, W - 10 - dw, 10, dw, 32, dl, A_DEMO, 0, in.demo ? B_MAIN : B_SOFT);
  // the backup of the devices and the settings, on the SD card
  const char* bl = tr("Backup");
  int bw = width(g, &fSM, bl) + 28;
  if (bw < 68) bw = 68;
  const int bxb = W - 10 - dw - 8 - bw;
  button(g, bxb, 10, bw, 32, bl, A_BACKUP_OPEN);
  header(g, tr("Settings"), bxb - 8);
  const int top = 50, rh = 42, x0 = 22, xr = W - 22;
  card(g, 10, top, W - 20, 5 * rh, CARD);
  for (int i = 1; i < 5; i++) g.drawFastHLine(x0, top + i * rh, xr - x0, GRID);
  // WiFi: everything about it is in its own menu
  int y = top;
  text(g, &fS, x0, y + rh / 2 + 1, "WiFi", INK, textdatum_t::middle_left);
  if (in.wifiMode == 1) snprintf(v, sizeof(v), tr("On · %u min"), (unsigned)in.wifiMinutes);
  else snprintf(v, sizeof(v), "%s", tr(in.wifiMode == 2 ? "Always on" : "Off"));
  if (in.staOk) snprintf(t, sizeof(t), "%s · %s", v, in.staSsid);
  else snprintf(t, sizeof(t), "%s", v);
  text(g, &fS, xr - 14, y + rh / 2 + 1, t, in.wifiMode ? ACC : DIM, textdatum_t::middle_right, W - 160);
  text(g, &fS, xr, y + rh / 2, "›", FAINT, textdatum_t::middle_right);
  reg(10, y, W - 20, rh, A_WIFI_OPEN);
  y += rh;
  // NMEA 2000 and language, side by side
  text(g, &fS, x0, y + rh / 2 + 1, "NMEA 2000", INK, textdatum_t::middle_left);
  toggle(g, 236, y + 8, in.n2kOn, in.n2kOn && !in.n2kHeard ? WARN : ACC);
  reg(10, y, 290, rh, A_N2K);
  const char* ln = scr::langName(scr::lang);
  int lw = width(g, &fS, ln);
  text(g, &fS, xr - 14, y + rh / 2 + 1, ln, ACC, textdatum_t::middle_right);
  text(g, &fS, xr - 14 - lw - 8, y + rh / 2 + 1, tr("Language"), INK, textdatum_t::middle_right, 110);
  text(g, &fS, xr, y + rh / 2, "›", FAINT, textdatum_t::middle_right);
  reg(300, y, W - 310, rh, A_LANG);
  y += rh;
  // three rows alike: a name, − value +, and something on the right
  const int sx = 168, sv = 88, cx = 356, cw = xr - cx + 4;
  auto name = [&](const char* s) { text(g, &fS, x0, y + rh / 2 + 1, s, INK, textdatum_t::middle_left, sx - x0 - 8); };
  // light: brightness, and the colours (a page of its own, to choose among them)
  name(tr("Light"));
  snprintf(t, sizeof(t), "%u %%", ui.bright);
  stepper(g, sx, y + 5, t, A_DIM, A_BRIGHT, sv);
  {
    card(g, cx, y + 5, cw, 32, EDGE);
    const Theme& tt = *themeOf(ui.theme);  // a dot in the theme's own page and blue
    g.fillSmoothCircle(cx + 15, y + 21, 7, tt.edge);
    g.fillSmoothCircle(cx + 15, y + 21, 6, tt.bg);
    g.fillSmoothCircle(cx + 15, y + 21, 3, tt.acc);
    text(g, &fT, cx + 27, y + 22, themeName(ui.theme), INK, textdatum_t::middle_left, cw - 27 - 16);
    text(g, &fS, cx + cw - 9, y + 21, "›", FAINT, textdatum_t::middle_right);
    reg(cx, y + 5, cw, 32, A_THEME_OPEN, 0, true);
  }
  y += rh;
  // the screen goes dark when nobody touches it; and turning the picture
  name(tr("Screen off"));
  if (ui.sleepMin) snprintf(t, sizeof(t), tr("After %u min"), (unsigned)ui.sleepMin);
  else snprintf(t, sizeof(t), "%s", tr("Never"));
  stepper(g, sx, y + 5, t, A_SLEEP_DN, A_SLEEP_UP, sv);
  button(g, cx, y + 5, cw, 32, tr("Rotate"), A_FLIP, 0, B_SOFT, &fS);
  y += rh;
  // the voice: how loud, and on or off
  name(tr("Voice"));
  snprintf(t, sizeof(t), "%u %%", ui.volume);
  stepper(g, sx, y + 5, t, A_VOL_DN, A_VOL_UP, sv);
  if (!in.voiceOk) {
    text(g, &fT, xr, y + rh / 2 + 1, tr("No sound"), DIM, textdatum_t::middle_right, cw);
  } else {
    toggle(g, xr - 46, y + 8, ui.voice, ACC);
    reg(cx, y, W - 10 - cx, rh, A_VOICE);
  }
  if (*ui.msg) toast(g, ui.msg, 110, 56);  // e.g. "Restarting …"
}

// WiFi: on or off, the network for internet, our own network, and updates
void menuWifi(lgfx::LovyanGFX& g, const Ui& ui, const Info& in) {
  char t[128], v[48];
  header(g, "WiFi");
  // off, on for a while, always
  if (in.wifiMode == 1) snprintf(v, sizeof(v), tr("On · %u min"), (unsigned)in.wifiMinutes);
  else snprintf(v, sizeof(v), "%s", tr("On 30 min"));
  {
    const char* lb[3] = {tr("Off"), v, tr("Always on")};
    const int sw = (W - 20 - 6) / 3;
    int ws[3] = {sw, sw, W - 20 - 6 - 2 * sw};
    segmented(g, 10, 50, 36, lb, ws, 3, in.wifiMode, A_WIFI_MODE, &fS);
  }
  const int top = 94, rh = 54, x0 = 22, bw = 120, bx = W - 22 - bw;
  card(g, 10, top, W - 20, 3 * rh, CARD);
  for (int i = 1; i < 3; i++) g.drawFastHLine(x0, top + i * rh, W - 2 * x0, GRID);
  int y = top;
  // the network for internet (a marina's or home WiFi)
  text(g, &fSM, x0, y + 23, "Internet", INK, textdatum_t::baseline_left);
  uint32_t col = DIM;
  // what it is now first (off, connected, connecting), then the network: the name alone read as connected
  if (!in.staWanted) snprintf(t, sizeof(t), "%s", tr("No network chosen"));
  else if (in.staOk) snprintf(t, sizeof(t), tr("Connected · %s · %s"), in.staSsid, in.ip), col = OK;
  else if (!in.wifiMode) snprintf(t, sizeof(t), tr("Off · uses %s when WiFi is on"), in.staSsid);
  else snprintf(t, sizeof(t), tr("Connecting to %s …"), in.staSsid), col = WARN;
  text(g, &fT, x0, y + 41, t, col, textdatum_t::baseline_left, bx - x0 - 10);
  button(g, bx, y + 11, bw, 32, tr("Choose"), A_NETS);
  y += rh;
  // our own network, for a phone
  text(g, &fSM, x0, y + 23, tr("Own network"), INK, textdatum_t::baseline_left);
  if (in.apOn) snprintf(t, sizeof(t), tr("%s · password %s · 192.168.4.1"), in.apSsid, in.apPass);
  else snprintf(t, sizeof(t), "%s", tr("Off now. On while WiFi is on for 30 min."));
  text(g, &fT, x0, y + 41, t, in.apOn ? ACC : DIM, textdatum_t::baseline_left, W - 2 * x0);
  y += rh;
  // updates, online: the row says so, with the version the display has
  snprintf(t, sizeof(t), tr("Updates · version %s"), in.fw);
  text(g, &fSM, x0, y + 23, t, INK, textdatum_t::baseline_left, bx - x0 - 10);
  col = DIM;
  if (*in.updErr) snprintf(t, sizeof(t), "%s", tr(in.updErr)), col = BAD;
  else if (*in.latest) {
    // when it was looked for: the answer is from the last check (at a start, or Check), not from now
    char ago[24];
    agoText(ago, sizeof(ago), in.updAgeS);
    if (in.newer) snprintf(t, sizeof(t), tr("Version %s is available · checked %s"), in.latest, ago), col = ACC;
    else snprintf(t, sizeof(t), tr("Up to date · checked %s"), ago), col = in.updAgeS < 3600 ? OK : DIM;
  }
  else if (!in.staWanted) snprintf(t, sizeof(t), "%s", tr("Choose a network with internet first."));
  else if (in.inet == 0) snprintf(t, sizeof(t), "%s", tr("No internet")), col = WARN;
  else snprintf(t, sizeof(t), "%s", tr("Not checked yet"));
  text(g, &fT, x0, y + 41, t, col, textdatum_t::baseline_left, bx - x0 - 10);
  if (*in.latest && in.newer) {
    snprintf(v, sizeof(v), tr("Install %s"), in.latest);
    button(g, bx, y + 11, bw, 32, v, A_UPD_INSTALL, 0, B_MAIN);
  } else {
    button(g, bx, y + 11, bw, 32, tr("Check"), A_UPD_CHECK, 0, B_SOFT, nullptr, in.staWanted);
  }
  if (*ui.msg) toast(g, ui.msg, 100, 70);  // e.g. "Restarting …" or an error
}

// four bars for the signal
void bars(lgfx::LovyanGFX& g, int x, int y, int rssi) {
  int n = rssi >= -55 ? 4 : rssi >= -65 ? 3 : rssi >= -75 ? 2 : 1;
  for (int i = 0; i < 4; i++) g.fillRect(x + i * 6, y - 4 - i * 3, 4, 4 + i * 3, i < n ? ACC : EDGE);
}

// The networks a search found, strongest first
void menuNets(lgfx::LovyanGFX& g, Ui& ui, const Info& in) {
  const int top = 52, rowH = 38, step = 44, rows = (CH - top + step - rowH) / step;
  const char* sl = tr(in.scanning ? "Searching …" : "Search");
  int sb = width(g, &fSM, sl) + 28;
  if (sb < 84) sb = 84;
  button(g, W - 10 - sb, 10, sb, 32, sl, A_SCAN, 0, B_SOFT, nullptr, !in.scanning);
  int right = listArrows(g, ui, in.netsN, rows, W - 10 - sb - 8);
  header(g, tr("Networks"), right);
  if (!in.netsN) {
    card(g, 10, top, W - 20, 90, CARD);
    text(g, &fSM, W / 2, top + 45, tr(in.scanning ? "Searching …" : "No networks found"), DIM,
         textdatum_t::middle_center);
  }
  for (int r = 0; r < rows && ui.scroll + r < in.netsN; r++) {
    int i = ui.scroll + r, y = top + r * step;
    const WifiNet& x = in.nets[i];
    bool cur = in.staWanted && !strcmp(x.ssid, in.staSsid);
    card(g, 10, y, W - 20, rowH, cur ? ACC : CARD);
    if (cur) g.fillSmoothRoundRect(12, y + 2, W - 24, rowH - 4, 4, CARD);
    text(g, &fSM, 22, y + 17, x.ssid, INK, textdatum_t::baseline_left, W - 90);
    const char* sub = cur ? (in.staOk ? tr("Connected") : tr("Chosen")) : x.open ? tr("Open, no password") : tr("Password");
    text(g, &fT, 22, y + 32, sub, cur ? ACC : DIM, textdatum_t::baseline_left, W - 90);
    bars(g, W - 46, y + 27, x.rssi);
    reg(10, y, W - 20, rowH, A_NET, i, true);
  }
}

// The password, typed on the screen
void menuPass(lgfx::LovyanGFX& g, const Ui& ui) {
  char t[96];
  snprintf(t, sizeof(t), tr("Password for %s"), ui.ssid);
  header(g, t);
  size_t len = strlen(ui.pass);
  card(g, 10, 50, W - 20, 36, ACC);
  if (*ui.msg) text(g, &fT, 22, 69, ui.msg, levelColor(ui.msgLevel), textdatum_t::middle_left, W - 44);
  else if (!len) text(g, &fT, 22, 69, tr("8-63 characters, or none for an open network"), DIM, textdatum_t::middle_left, W - 44);
  else {
    snprintf(t, sizeof(t), "%s_", ui.pass);  // shown as typed: nobody else is looking at the screen
    text(g, &fS, 22, 69, t, INK, textdatum_t::middle_left, W - 44);
  }
  static const char* const ROWS[4][3] = {
      {"qwertyuiop", "asdfghjkl", "zxcvbnm.-"},
      {"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM.-"},
      {"1234567890", "@#$%&*()'", "_=+/:;!?,"},
      {"1234567890", "\"<>[]{}\\|", "^`~.-_:;,"},
  };
  const int kw = 43, kh = 39, gap = 4, x0 = 7, y0 = 94;
  const char* const* rs = ROWS[ui.kb < 4 ? ui.kb : 0];
  for (int r = 0; r < 3; r++) {
    int y = y0 + r * (kh + gap), x = x0;
    if (r == 2) {  // shift first on the third row
      button(g, x, y, kw, kh, "↑", A_KBSHIFT, 0, ui.kb == 1 || ui.kb == 3 ? B_MAIN : B_SOFT, &fR);
      x += kw + gap;
    }
    for (const char* p = rs[r]; *p; p++, x += kw + gap) {
      char k[2] = {*p, 0};
      button(g, x, y, kw, kh, k, A_KB, *p, B_SOFT, &fR);
    }
    if (r == 1) button(g, x, y, kw, kh, "←", A_KBDEL, 0, B_SOFT, &fR);
  }
  int y = y0 + 3 * (kh + gap), wide = 2 * kw + gap, sp = 10 * kw + 9 * gap - 2 * wide - 2 * gap;
  button(g, x0, y, wide, kh, ui.kb >= 2 ? "abc" : "123", A_KBSYM, 0, B_SOFT, &fSM);
  button(g, x0 + wide + gap, y, sp, kh, "", A_KB, ' ', B_SOFT, &fSM);
  bool ok = len == 0 || (len >= 8 && len <= 63);
  button(g, x0 + wide + gap + sp + gap, y, wide, kh, "OK", A_KBOK, 0, B_MAIN, &fSM, ok);
}

void menuNear(lgfx::LovyanGFX& g, Ui& ui, const scr::Dev* d, int n, const Info& in) {
  // Replace: a new unit for this device, so only devices of its kind (any, while its kind is not known)
  const bool swap = ui.swap >= 0 && ui.swap < n;
  const uint8_t kind = swap ? d[ui.swap].rt : 0;
  int idx[16], k = 0;
  for (int i = 0; i < in.nearN && k < 16; i++)
    if (!swap || !kind || !in.near[i].rt || in.near[i].rt == kind) idx[k++] = i;
  const int top = swap ? 76 : 52, rowH = 44, step = 50, rows = (CH - top + step - rowH) / step;
  int right = listArrows(g, ui, k, rows, W - 10);
  if (swap) {
    char t[96];
    snprintf(t, sizeof(t), tr("New unit for %s"), d[ui.swap].name);
    header(g, t, right);
    text(g, &fT, 12, 66, tr("The new one keeps its name, NMEA 2000 instance and settings."), DIM,
         textdatum_t::baseline_left, W - 24);
  } else {
    header(g, tr("Add device"), right);
  }
  if (!k) {
    card(g, 10, top, W - 20, 120, CARD);
    text(g, &fSM, W / 2, top + 34, tr(swap ? "No new device of the same kind heard" : "No new Victron devices heard"), DIM,
         textdatum_t::middle_center, W - 40);
    text(g, &fT, W / 2, top + 64, tr(swap ? "Turn on Instant readout on the new one in VictronConnect"
                                          : "Turn on Instant readout in VictronConnect"),
         DIM, textdatum_t::middle_center, W - 40);
    text(g, &fT, W / 2, top + 84, tr("and bring the screen closer"), DIM, textdatum_t::middle_center, W - 40);
    return;
  }
  for (int r = 0; r < rows && ui.scroll + r < k; r++) {
    const int ni = idx[ui.scroll + r];
    const Near& x = in.near[ni];
    int y = top + r * step;
    char t[96], m[24];
    snprintf(m, sizeof(m), "%02X:%02X:%02X:%02X:%02X:%02X", (unsigned)(x.mac >> 40 & 255), (unsigned)(x.mac >> 32 & 255),
             (unsigned)(x.mac >> 24 & 255), (unsigned)(x.mac >> 16 & 255), (unsigned)(x.mac >> 8 & 255),
             (unsigned)(x.mac & 255));
    card(g, 10, y, W - 20, rowH, CARD);
    text(g, &fSM, 22, y + 19, *x.name ? x.name : typeName(x.rt), x.readout ? INK : DIM, textdatum_t::baseline_left, W - 90);
    if (x.readout) snprintf(t, sizeof(t), "%s · %s · %d dBm", typeName(x.rt), m, x.rssi);
    else snprintf(t, sizeof(t), "%s · %s", m, tr("Instant readout is off"));
    text(g, &fT, 22, y + 35, t, x.readout ? DIM : WARN, textdatum_t::baseline_left, W - 90);
    if (x.readout) {
      g.fillSmoothCircle(W - 38, y + rowH / 2, 13, ACC);
      text(g, &fR, W - 38, y + rowH / 2, "+", ACC_INK, textdatum_t::middle_center);
      reg(10, y, W - 20, rowH, A_NEAR, ni, true);
    }
  }
}

void menuKey(lgfx::LovyanGFX& g, const Ui& ui) {
  char t[96];
  snprintf(t, sizeof(t), tr("Key for %s"), ui.who);
  header(g, t);
  // where the key is in VictronConnect, with its words, and the MAC to check it is the same device
  text(g, &fT, 12, 62, "VictronConnect › Product info › Encryption data › SHOW", DIM, textdatum_t::baseline_left, W - 24);
  if (*ui.msg) {
    text(g, &fT, 12, 80, ui.msg, levelColor(ui.msgLevel), textdatum_t::baseline_left, W - 24);
  } else {
    char mac[16];
    snprintf(mac, sizeof(mac), "%012llx", (unsigned long long)(ui.mac & 0xFFFFFFFFFFFFULL));
    snprintf(t, sizeof(t), tr("Type the Encryption Key · MAC %s"), mac);
    text(g, &fT, 12, 80, t, INK, textdatum_t::baseline_left, W - 24);
  }
  // the key in groups of four, small letters as in VictronConnect, with the empty places marked
  char shown[48] = "";
  size_t len = strlen(ui.key), k = 0;
  for (size_t i = 0; i < 32; i++) {
    if (i && i % 4 == 0) shown[k++] = ' ';
    shown[k++] = i < len ? ui.key[i] : '_';
  }
  shown[k] = 0;
  card(g, 10, 88, W - 20, 34, ACC);
  text(g, &fM, W / 2, 106, shown, INK, textdatum_t::middle_center, W - 40);
  static const char K[] = "0123456789abcdef";
  const int kw = 72, kh = 40, gap = 6, x0 = (W - 6 * kw - 5 * gap) / 2, y0 = 130;
  for (int i = 0; i < 18; i++) {
    int c = i % 6, r = i / 6, x = x0 + c * (kw + gap), y = y0 + r * (kh + gap);
    if (i < 16) {
      char s[2] = {K[i], 0};
      button(g, x, y, kw, kh, s, A_KEYCH, K[i], B_SOFT, &fR);
    } else if (i == 16) {
      button(g, x, y, kw, kh, "←", A_KEYDEL, 0, B_SOFT, &fR);
    } else {
      button(g, x, y, kw, kh, "OK", A_KEYOK, 0, B_MAIN, &fSM, len == 32);
    }
  }
}

// The backup: what the SD card holds, saving and restoring, and how a display is changed
void menuBackup(lgfx::LovyanGFX& g, const Ui& ui, const Info& in) {
  char t[128], ago[24];
  // erase everything: at the right of the header, pressed twice, in red
  const char* fr = tr("Factory reset");
  int fw = width(g, &fSM, fr) + 28;
  if (fw < 96) fw = 96;
  button(g, W - 10 - fw, 10, fw, 32, fr, A_FACTORY, 0, B_DANGER);
  header(g, tr("Backup"), W - 10 - fw - 8);
  const int x0 = 24;
  card(g, 10, 50, W - 20, 128, CARD);
  text(g, &fSM, x0, 74, tr("SD card"), INK, textdatum_t::baseline_left);
  uint32_t col = DIM;
  ago[0] = 0;
  if (in.unixNow && in.sdSaved && in.unixNow >= in.sdSaved) agoText(ago, sizeof(ago), in.unixNow - in.sdSaved);
  if (in.sd == 0) {
    snprintf(t, sizeof(t), "%s", tr("No SD card. Put one (FAT32) in the slot on the back."));
  } else if (in.sd == 1) {
    snprintf(t, sizeof(t), "%s", tr(in.realDevices ? "No backup on the card yet." : "No backup on the card. Add the devices first."));
    col = WARN;
  } else if (in.sdForeign) {
    if (*ago) snprintf(t, sizeof(t), tr("A backup from another display: %d devices · saved %s"), in.sdDevices, ago);
    else snprintf(t, sizeof(t), tr("A backup from another display: %d devices"), in.sdDevices);
    col = WARN;
  } else if (in.sdSame) {
    if (*ago) snprintf(t, sizeof(t), tr("Saved · %d devices and the settings · %s"), in.sdDevices, ago);
    else snprintf(t, sizeof(t), tr("Saved · %d devices and the settings"), in.sdDevices);
    col = OK;
  } else {
    snprintf(t, sizeof(t), tr("An older backup: %d devices. A new one is saved in a moment."), in.sdDevices);
  }
  wrap(g, &fT, x0, 94, t, col, W - 2 * x0, 16);
  // the buttons: look again without a card; save; restore (pressed twice)
  int bx = x0;
  const int by = 128, bh = 36;
  auto btn = [&](const char* l, Act a, Style st, bool on = true) {
    int w = width(g, &fSM, l) + 32;
    if (w < 110) w = 110;
    button(g, bx, by, w, bh, l, a, 0, st, nullptr, on);
    bx += w + 10;
  };
  if (in.sd == 0) {
    btn(tr("Look again"), A_BACKUP_OPEN, B_SOFT);
    btn(tr("Change display"), A_HANDOVER, B_SOFT, in.realDevices > 0 && !demoNow);
  } else {
    // another display's backup (or this one has nothing): Restore first and in blue; its own: Save first
    const bool restoreFirst = in.sd == 2 && (in.sdForeign || !in.realDevices);
    auto restore = [&] {
      if (in.sd == 2)
        btn(tr("Restore"), A_BK_RESTORE, restoreFirst ? B_MAIN : B_SOFT);
    };
    if (restoreFirst) restore();
    btn(tr("Save now"), A_BK_SAVE, B_SOFT,
        in.realDevices > 0 && !demoNow);
    if (!restoreFirst) restore();
    // the display itself broken or failing: a backup now, and how to go on with a new one
    btn(tr("Change display"), A_HANDOVER, B_SOFT, in.realDevices > 0 && !demoNow);
  }
  // what it is for
  card(g, 10, 186, W - 20, 70, CARD);
  wrap(g, &fT, x0, 206, tr("The devices with their keys and all settings, WiFi too. Saved by itself when something changes."),
       DIM, W - 2 * x0, 16);
  wrap(g, &fT, x0, 240, tr("New display: move the card to it and tap Restore."), INK, W - 2 * x0, 16);
  if (*ui.msg) toast(g, ui.msg, 110, 56);
}

// The colours: every theme as a small picture of the overview in its own colours; a tap chooses it
void menuTheme(lgfx::LovyanGFX& g, const Ui& ui) {
  header(g, tr("Colours"));
  const int gap = 8, tw = (W - 20 - 2 * gap) / 3, thh = (CH - 52 - 8 - gap) / 2;
  const Theme* page = th;
  for (int i = 0; i < T_COUNT; i++) {
    const int x = 10 + (i % 3) * (tw + gap), y = 52 + (i / 3) * (thh + gap);
    const bool sel = ui.theme == i;
    const Theme& t = *themeOf((uint8_t)i);
    // the frame: the page's blue around the chosen one
    g.fillSmoothRoundRect(x, y, tw, thh, 8, sel ? page->acc : page->edge);
    g.fillSmoothRoundRect(x + (sel ? 3 : 1), y + (sel ? 3 : 1), tw - (sel ? 6 : 2), thh - (sel ? 6 : 2), sel ? 6 : 7, t.bg);
    // a source, the battery filled two thirds, the loads, and the line between them
    const int px = x + 12, py = y + 12, ph = thh - 44;
    auto box = [&](int bx, int by, int bw, int bh, uint32_t edge) {
      g.fillSmoothRoundRect(bx, by, bw, bh, 4, edge);
      g.fillSmoothRoundRect(bx + 1, by + 1, bw - 2, bh - 2, 3, t.card);
    };
    const int bW = 34, bX = x + tw / 2 - bW / 2, sW = (bX - px) - 10, lX = bX + bW + 10, lW = x + tw - 12 - lX;
    box(px, py + ph / 2 - 14, sW, 28, t.acc);
    box(bX, py, bW, ph, t.edge);
    const int fh = (ph - 4) * 2 / 3;
    g.fillSmoothRoundRect(bX + 2, py + ph - 2 - fh, bW - 4, fh, 2, t.fill);
    box(lX, py + ph / 2 - 11, lW, 22, t.edge);
    g.fillRect(px + sW, py + ph / 2 - 1, bX - px - sW, 3, t.acc);
    g.fillSmoothCircle(px + sW + (bX - px - sW) / 2, py + ph / 2, 3, t.spark);
    g.fillRect(bX + bW, py + ph / 2 - 1, lX - bX - bW, 3, t.edge);
    g.fillRect(px + 6, py + ph / 2 - 6, sW - 12, 3, t.ink);  // a figure, in the ink
    g.fillRect(px + 6, py + ph / 2 + 3, (sW - 12) * 2 / 3, 2, t.dim);
    g.fillRect(bX + 7, py + 8, bW - 14, 4, t.ink);
    text(g, &fSM, x + tw / 2, y + thh - 16, themeName((uint8_t)i), t.ink, textdatum_t::middle_center, tw - 12);
    reg(x, y, tw, thh, A_THEME, i, true);
  }
}

void menu(lgfx::LovyanGFX& g, Ui& ui, const scr::Dev* d, int n, const Info& in) {
  switch (ui.view) {
    case V_DEVICE: menuDevice(g, ui, d, n, in); break;
    case V_SETTINGS: menuSettings(g, ui, in); break;
    case V_NEAR: menuNear(g, ui, d, n, in); break;
    case V_KEY: menuKey(g, ui); break;
    case V_WIFI: menuWifi(g, ui, in); break;
    case V_NETS: menuNets(g, ui, in); break;
    case V_PASS: menuPass(g, ui); break;
    case V_BACKUP: menuBackup(g, ui, in); break;
    case V_THEME: menuTheme(g, ui); break;
    default: menuList(g, ui, d, n, in); break;
  }
}

// The tabs at the bottom, as cards with an icon; the open one in blue
void tabs(lgfx::LovyanGFX& g, Page p, const scr::Dev* d, int n, bool sun) {
  Page P[4];
  const char* L[4];
  const Mask* I[4];
  int k = 0;
  P[k] = P_HOME, L[k] = tr("Overview"), I[k++] = &ICON_FLOW15;
  if (sun) P[k] = P_SOLAR, L[k] = tr("Solar"), I[k++] = &ICON_SUN15;
  P[k] = P_HIST, L[k] = tr("History"), I[k++] = &ICON_CHART15;
  P[k] = P_MENU, L[k] = tr("Menu"), I[k++] = &ICON_MENU15;
  scr::Level bad = worst(d, n);  // something wrong: a dot on Menu
  const int gap = 8, tw = (W - 20 - (k - 1) * gap) / k, y = CH + 4, h = 40;
  for (int i = 0; i < k; i++) {
    int x = 10 + i * (tw + gap);
    bool on = P[i] == p;
    uint32_t col = on ? ACC : DIM;
    card(g, x, y, tw, h, on ? ACC : EDGE);
    const lgfx::IFont* f = on ? &fSB : &fS;
    int lw = width(g, f, L[i]), iw = I[i]->w + 6;
    if (lw + iw > tw - 12) f = on ? &fTB : &fT, lw = width(g, f, L[i]);
    if (lw + iw > tw - 12) iw = 0;  // no room for the icon
    int x0 = x + (tw - lw - iw) / 2;
    if (iw) icon(g, *I[i], x0, y + (h - I[i]->h) / 2, col);
    text(g, f, x0 + iw, y + h / 2 + 1, L[i], col, textdatum_t::middle_left, tw - 8);
    if (P[i] == P_MENU && bad >= scr::L_WARN) dot(g, x + tw - 10, y + 10, levelColor(bad));
    reg(x, CH, tw + (i < k - 1 ? gap : 10), TAB_H, A_TAB, P[i]);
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
  wT.set(FONT_T, FONT_T_LEN), fT.loadFont(&wT);
  wTB.set(FONT_TB, FONT_TB_LEN), fTB.loadFont(&wTB);
  wS.set(FONT_S, FONT_S_LEN), fS.loadFont(&wS);
  wSM.set(FONT_SM, FONT_SM_LEN), fSM.loadFont(&wSM);
  wSB.set(FONT_SB, FONT_SB_LEN), fSB.loadFont(&wSB);
  wH2.set(FONT_H2, FONT_H2_LEN), fH2.loadFont(&wH2);
  wR.set(FONT_R, FONT_R_LEN), fR.loadFont(&wR);
  wM.set(FONT_M, FONT_M_LEN), fM.loadFont(&wM);
  wL.set(FONT_L, FONT_L_LEN), fL.loadFont(&wL);
  wV.set(FONT_V, FONT_V_LEN), fV.loadFont(&wV);
  wB.set(FONT_B, FONT_B_LEN), fB.loadFont(&wB);
  wX.set(FONT_X, FONT_X_LEN), fX.loadFont(&wX);
}

void askBox(lgfx::LovyanGFX& g, const Ui& ui, const Info& in);  // below

const char* themeName(uint8_t t) {
  static const char* const N[T_COUNT] = {"Day", "Night", "Red night", "Ocean", "Sand", "Sunlight"};
  return tr(N[t < T_COUNT ? t : 0]);
}
bool themeDark(uint8_t t) { return t == T_NIGHT || t == T_RED || t == T_OCEAN; }

void draw(lgfx::LovyanGFX& g, Ui& ui, const scr::Dev* d, int n, const Info& in, uint32_t ms) {
  nb = 0;
  flowMoving = false;
  th = themeOf(ui.theme);
  g.setTextSize(1);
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
  tabs(g, ui.page, d, n, sun);
  if (in.demo) {  // never mistaken for the real boat: DEMO over the top of the tabs
    const char* dm = "DEMO";
    int w = width(g, &fTB, dm) + 16;
    g.fillSmoothRoundRect(W / 2 - w / 2, CH - 6, w, 16, 8, WARN);
    text(g, &fTB, W / 2, CH + 2, dm, onFill(), textdatum_t::middle_center);
  }
  if (ui.confirm && ui.page == P_MENU && (ui.view == V_BACKUP || ui.view == V_LIST)) askBox(g, ui, in);
  else ui.confirm = 0;
}

// Restore, replacing another display's backup and the factory reset are asked once more in a box over
// the page, with Cancel and a red Yes: two taps in different places, so a slip of the finger (or a tap
// twice on the same spot) does nothing. While it is up nothing else on the page can be pressed.
void askBox(lgfx::LovyanGFX& g, const Ui& ui, const Info& in) {
  nb = 0;  // the page's buttons go
  g.fillRectAlpha(0, 0, W, H, 170, BG);
  const int x = 30, y = 28, w = W - 60, h = 212, xi = x + 22, wi = w - 44;
  if (ui.confirm >= 4) {  // changing the display: a backup now, then the steps
    const bool done = ui.confirm == 5, card_ = in.sd > 0;
    card(g, x, y, w, h, done ? OK : ACC);
    text(g, &fH2, xi, y + 36, tr(done ? "Ready for the new display" : "Change to a new display?"), INK,
         textdatum_t::baseline_left, wi);
    int ty = y + 64;
    if (done) {
      char t[96];
      snprintf(t, sizeof(t), tr("Saved on the SD card: %d devices and the settings."), in.sdDevices);
      text(g, &fT, xi, ty, t, OK, textdatum_t::baseline_left, wi);
      const char* steps[3] = {tr("1. Switch this display off."), tr("2. Move the SD card to the new display."),
                              tr("3. Start the new one and tap Restore.")};
      for (int i = 0; i < 3; i++) wrap(g, &fS, xi, ty + 26 + i * 22, steps[i], INK, wi, 18);
    } else if (card_) {
      wrap(g, &fT, xi, ty, tr("A new backup is saved on the SD card now: the devices, their keys and all settings."), DIM, wi, 16);
      wrap(g, &fT, xi, ty + 40, tr("Then the display tells you how to move it to the new one."), INK, wi, 16);
    } else {
      wrap(g, &fT, xi, ty, tr("There is no SD card in the display. Put one (FAT32) in the slot on the back, then tap Change display again."),
           DIM, wi, 16);
      wrap(g, &fT, xi, ty + 40, tr("Or download the backup on the web page (Settings, Backup) and restore it there on the new display."),
           INK, wi, 16);
    }
    const int by = y + h - 58;
    if (done || !card_) {
      button(g, xi, by, wi, 40, "OK", A_ASK_NO, 0, B_MAIN);
    } else {
      const int bw = (wi - 12) / 2;
      button(g, xi, by, bw, 40, tr("Cancel"), A_ASK_NO, 0, B_SOFT);
      button(g, xi + bw + 12, by, bw, 40, tr("Save the backup"), A_ASK_YES, 0, B_MAIN);
    }
    return;
  }
  card(g, x, y, w, h, ui.confirm == 2 ? WARN : BAD);
  char t[128], ago[24];
  const char *title, *yes;
  int ty = y + 66;
  if (ui.confirm == 1) {
    title = tr("Restore the backup?"), yes = tr("Yes, restore");
    ago[0] = 0;
    if (in.unixNow && in.sdSaved && in.unixNow >= in.sdSaved) agoText(ago, sizeof(ago), in.unixNow - in.sdSaved);
    if (*ago) snprintf(t, sizeof(t), tr("%d devices and the settings · saved %s"), in.sdDevices, ago);
    else snprintf(t, sizeof(t), tr("%d devices and the settings"), in.sdDevices);
    int ey = ty + 24;
    if (width(g, &fSM, t) > wi) ey += 19;  // two lines (Swedish, Finnish)
    wrap(g, &fSM, xi, ty, t, INK, wi, 19);
    wrap(g, &fT, xi, ey, tr("They replace the devices and settings the display has now, WiFi too. The display restarts."),
         DIM, wi, 16);
  } else if (ui.confirm == 2) {
    title = tr("Replace the backup on the card?"), yes = tr("Yes, replace");
    wrap(g, &fT, xi, ty, tr("It is another display's backup. Saving replaces it with this display's devices and settings."),
         DIM, wi, 16);
  } else {
    title = tr("Erase everything?"), yes = tr("Yes, erase");
    wrap(g, &fT, xi, ty, tr("Erases the devices, their keys, all settings, WiFi and the history, and restarts as new."),
         DIM, wi, 16);
    wrap(g, &fT, xi, ty + 40, tr("The backup on the SD card stays, so it can be restored."), INK, wi, 16);
  }
  text(g, &fH2, xi, y + 36, title, ui.confirm == 2 ? INK : BAD, textdatum_t::baseline_left, wi);
  // Cancel at the left, Yes at the right: neither where the first tap was
  const int bw = (wi - 12) / 2, by = y + h - 58;
  button(g, xi, by, bw, 40, tr("Cancel"), A_ASK_NO, 0, B_SOFT);
  button(g, xi + bw + 12, by, bw, 40, yes, A_ASK_YES, 0, B_ALERT);
}

bool pulsing() { return flowMoving; }

int drawPulse(lgfx::LovyanGFX& g, uint32_t ms, int rects[2][4]) { return flowLayer(g, ms, rects); }

void splash(lgfx::LovyanGFX& g, const char* line, uint8_t theme, float progress) {
  th = themeOf(theme);
  g.setTextSize(1);
  g.fillScreen(BG);
  const int top = 94, x = 70;
  icon(g, ICON_LOGO52, x, top, ACC);
  text(g, &fX, x + 66, top + 25, "Spruce Hill", INK, textdatum_t::baseline_left);
  text(g, &fH2, x + 66, top + 47, "Victron Bridge", ACC, textdatum_t::baseline_left, W - x - 66 - 10);
  text(g, &fT, x + 66, top + 68, tr("Service battery · engine charging · solar"), DIM, textdatum_t::baseline_left,
       W - x - 66 - 10);
  // a bar the whole width, filled as far as it has come
  const int by = top + 94;
  g.fillRect(0, by, W, 6, mix(BG, ACC, 0.28f));
  if (progress > 0) {
    int w = (int)lroundf(W * (progress > 1 ? 1 : progress));
    g.fillSmoothRoundRect(-6, by, w + 6, 6, 3, ACC);
  }
  text(g, &fS, x, by + 34, line, DIM, textdatum_t::baseline_left, W - x - 10);
}

// ------------------------------------------------------------ update ----

namespace {
constexpr int UPD_CX = W / 2, UPD_CY = 80, UPD_R = 26;                 // the ring of dots
constexpr int UPD_BX = 80, UPD_BY = 186, UPD_BW = W - 160, UPD_BH = 6;  // the bar

void updRing(lgfx::LovyanGFX& g, uint32_t ms) {
  g.fillRect(UPD_CX - UPD_R - 8, UPD_CY - UPD_R - 8, 2 * UPD_R + 16, 2 * UPD_R + 16, BG);
  constexpr int N = 12;
  const int head = (int)(ms / 90 % N);  // once round in about a second
  for (int i = 0; i < N; i++) {
    int behind = (head - i + N) % N;      // 0: the head, then fading behind it
    float k = behind < 7 ? 1.0f - behind / 7.0f : 0.0f;
    float a = i * 6.2831853f / N - 1.5707963f;
    int x = UPD_CX + (int)lroundf(UPD_R * cosf(a)), y = UPD_CY + (int)lroundf(UPD_R * sinf(a));
    g.fillSmoothCircle(x, y, behind == 0 ? 5 : 4, mix(EDGE, ACC, k));
  }
}

void updBar(lgfx::LovyanGFX& g, float p, uint32_t ms) {
  g.fillRect(UPD_BX - 4, UPD_BY - 4, UPD_BW + 8, UPD_BH + 8, BG);
  g.fillSmoothRoundRect(UPD_BX, UPD_BY, UPD_BW, UPD_BH, UPD_BH / 2, mix(BG, ACC, 0.28f));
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
      float k = 0.4f * (1 - fabsf(dx) / 14.0f);
      g.drawFastVLine(x, UPD_BY + 1, UPD_BH - 2, mix(ACC, knob(), k));
    }
  }
}
}  // namespace

void updateScreen(lgfx::LovyanGFX& g, uint8_t theme, const char* title, const char* line, const char* note,
                  float progress, uint32_t ms) {
  th = themeOf(theme);
  g.setTextSize(1);
  g.fillScreen(BG);
  updRing(g, ms);
  text(g, &fH2, W / 2, 150, title, INK, textdatum_t::middle_center, W - 40);
  updBar(g, progress, ms);
  text(g, &fS, W / 2, 218, line, DIM, textdatum_t::middle_center, W - 40);
  if (note && *note) text(g, &fTB, W / 2, 256, note, WARN, textdatum_t::middle_center, W - 40);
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
  // a button or a card of its own: within its round corners
  for (int i = nb - 1; i >= 0; i--) {
    const Btn& b = btns[i];
    if (!b.round || b.x != rx || b.y != ry || b.w != rw || b.h != rh) continue;
    const int r = 6, ir = (INK >> 16) & 0xFF, ig = (INK >> 8) & 0xFF, ib = INK & 0xFF;
    for (int y = ry; y < ry + rh; y++)
      for (int x = rx; x < rx + rw; x++) {
        int dx = x < rx + r ? rx + r - x : x >= rx + rw - r ? x - (rx + rw - r - 1) : 0;
        int dy = y < ry + r ? ry + r - y : y >= ry + rh - r ? y - (ry + rh - r - 1) : 0;
        if (dx * dx + dy * dy > r * r) continue;
        uint16_t& p = buf[y * w + x];
        uint16_t v = (uint16_t)(p << 8 | p >> 8);
        int cr = (v >> 8) & 0xF8, cg = (v >> 3) & 0xFC, cb = (v << 3) & 0xF8;
        cr += (ir - cr) * 72 / 256, cg += (ig - cg) * 72 / 256, cb += (ib - cb) * 72 / 256;
        v = (uint16_t)(((cr & 0xF8) << 8) | ((cg & 0xFC) << 3) | (cb >> 3));
        p = (uint16_t)(v << 8 | v >> 8);
      }
    return;
  }
  const uint16_t bg = pack(BG);
  uint32_t nbg = 0;
  for (int y = ry; y < ry + rh; y++)
    for (int x = rx; x < rx + rw; x++) nbg += buf[y * w + x] == bg;
  // mostly a card: only the card, not the page around its round corners; mostly the page: all of it
  const bool button = nbg < (uint32_t)rw * rh / 2;
  const int k = button ? 72 : 36;  // of 256, towards the ink: darker by day, lighter at night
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

void doSave(Ui& ui, const Actions& a) {
  const char* err = a.backupSave ? a.backupSave() : "";
  snprintf(ui.msg, sizeof(ui.msg), "%s", err ? tr(err) : tr("Saved on the SD card"));
  ui.msgLevel = err ? scr::L_BAD : scr::L_OK;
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
                       ALARM[] = {0, 10, 15, 20, 25, 30, 40, 50},  // %, 0 = off
                       START[] = {0, 110, 112, 114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 128};  // 0.1 V
  bool keepMsg = false;
  switch (b->act) {
    case A_TAB:  // Menu always opens on the whole device list
      ui.page = (Page)b->arg;
      ui.view = V_LIST;
      ui.scroll = 0;
      ui.group = 0;
      ui.swap = -1;
      break;
    case A_CHARGES:
      if (a.charges && ui.sel >= 0 && ui.sel < n) a.charges(ui.sel, (uint8_t)b->arg);
      break;
    case A_GROUP: {  // a card on the overview: its one device, or a list of its devices
      int first = -1, k = groupCount(d, n, (uint8_t)b->arg, &first);
      if (!k) break;
      ui.page = P_MENU;
      ui.group = (uint8_t)b->arg;
      ui.scroll = 0;
      ui.armed = false;
      if (k == 1) ui.view = V_DEVICE, ui.sel = first;
      else ui.view = V_LIST;
      break;
    }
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
    case A_BACKUP_OPEN:
      ui.view = V_BACKUP;
      ui.confirm = 0;
      if (a.backupLook) a.backupLook();
      break;
    case A_BK_SAVE:
      if (in.sd == 2 && in.sdForeign) {  // another display's backup: asked first
        ui.confirm = 2;
        return true;
      }
      doSave(ui, a);
      keepMsg = true;
      break;
    case A_BK_RESTORE:  // asked first, also on a new display's device list
      ui.confirm = 1;
      return true;
    case A_ASK_NO:
      ui.confirm = 0;
      break;
    case A_ASK_YES: {
      const uint8_t c = ui.confirm;
      ui.confirm = 0;
      keepMsg = true;
      if (c == 4) {  // change display: the backup now, then the steps (or why it could not be saved)
        doSave(ui, a);
        if (ui.msgLevel == scr::L_OK) {
          ui.msg[0] = 0;
          ui.confirm = 5;
          return true;
        }
      } else if (c == 2) {
        doSave(ui, a);
      } else if (c == 1) {
        const char* err = a.backupRestore ? a.backupRestore() : "";
        snprintf(ui.msg, sizeof(ui.msg), "%s", err ? tr(err) : tr("Restoring … restarting"));
        ui.msgLevel = err ? scr::L_BAD : scr::L_INFO;
      } else if (c == 3) {
        if (a.factoryReset) a.factoryReset();
        snprintf(ui.msg, sizeof(ui.msg), "%s", tr("Erasing … restarting"));
        ui.msgLevel = scr::L_INFO;
      } else {
        keepMsg = false;
      }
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
    case A_THEME_OPEN: ui.view = V_THEME; break;
    case A_THEME:
      if (b->arg >= 0 && b->arg < T_COUNT) ui.theme = (uint8_t)b->arg, ui.settingsChanged = true;
      break;
    case A_FACTORY:  // asked first: everything goes, the display starts as new
      ui.confirm = 3;
      return true;
    case A_HANDOVER:  // the display itself is to be changed
      ui.confirm = 4;
      return true;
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
    case A_START_DN: ui.startTenths = stepTo(ui.startTenths, -1, START, sizeof(START)); ui.settingsChanged = true; break;
    case A_START_UP: ui.startTenths = stepTo(ui.startTenths, 1, START, sizeof(START)); ui.settingsChanged = true; break;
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
      if (ui.group && (ui.view == V_LIST || (ui.view == V_DEVICE && groupCount(d, n, ui.group) <= 1))) {
        ui.page = P_HOME;  // opened from the overview: back there
        ui.view = V_LIST;
        ui.group = 0;
        ui.scroll = 0;
        break;
      }
      if (ui.view == V_NEAR && ui.swap >= 0 && ui.swap < n) {  // Replace: back to the device's page
        ui.view = V_DEVICE, ui.sel = ui.swap, ui.swap = -1, ui.scroll = 0;
        break;
      }
      ui.view = ui.view == V_KEY ? V_NEAR : ui.view == V_WIFI || ui.view == V_BACKUP || ui.view == V_THEME ? V_SETTINGS
              : ui.view == V_NETS ? V_WIFI : ui.view == V_PASS ? V_NETS : V_LIST;
      memset(ui.pass, 0, sizeof(ui.pass));
      ui.scroll = 0;
      break;
    case A_ADD: ui.view = V_NEAR; ui.scroll = 0; ui.swap = -1; break;
    case A_SWAP:  // a new unit for this device: choose it among those heard, then its key
      if (ui.sel < 0 || ui.sel >= n) break;
      ui.swap = ui.sel;
      ui.view = V_NEAR;
      ui.scroll = 0;
      break;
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
      if (strlen(ui.key) != 32 || (ui.swap >= 0 ? !a.replaceDevice : !a.addDevice)) return false;
      auto hx = [](char c) {
        return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
      };
      uint8_t k[16];
      for (int i = 0; i < 16; i++) {
        int hi = hx(ui.key[2 * i]), lo = hx(ui.key[2 * i + 1]);
        if (hi < 0 || lo < 0) return false;  // the keys on the screen only give 0-9 and a-f
        k[i] = (uint8_t)(hi << 4 | lo);
      }
      if (ui.swap >= 0) {  // Replace: the new unit in the old one's place
        if (ui.swap >= n) return false;
        const char* err = a.replaceDevice(ui.swap, ui.mac, k);
        keepMsg = true;
        if (err) {
          snprintf(ui.msg, sizeof(ui.msg), "%s", tr(err));
          ui.msgLevel = scr::L_BAD;
        } else {
          snprintf(ui.msg, sizeof(ui.msg), tr("%s replaced. The key fits."), d[ui.swap].name);
          ui.msgLevel = scr::L_OK;
          ui.view = V_DEVICE, ui.sel = ui.swap, ui.swap = -1, ui.scroll = 0;
        }
        break;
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
      ui.group = 0;
      ui.view = V_LIST;
      ui.scroll = 0;
      break;
    case A_UP: if (ui.scroll > 0) ui.scroll -= 3; if (ui.scroll < 0) ui.scroll = 0; break;
    case A_DOWN: ui.scroll += 3; break;
  }
  if (b->act != A_DELETE) ui.armed = false;
  ui.confirm = 0;  // the box only stays up until something is pressed
  if (!keepMsg && b->act != A_KEYCH && b->act != A_KEYDEL) ui.msg[0] = 0;
  (void)d;
  return true;
}

}  // namespace screen
