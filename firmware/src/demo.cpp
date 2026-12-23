#include "demo.h"
#include <math.h>
#include <string.h>
#include "victron_ble.h"

namespace demo {

namespace {

// Bit fields packed like Victron's records (little endian, LSB first), then decoded by the same
// code as the real ones, so the demo shows exactly what real devices would
struct Pack {
  uint8_t b[16];
  void clear() { memset(b, 0, sizeof(b)); }
  void put(int start, int n, uint32_t v) {
    for (int i = 0; i < n; i++)
      if (v >> i & 1) b[(start + i) >> 3] |= 1 << ((start + i) & 7);
  }
};
uint32_t s16(double v, double k) { return (uint16_t)(int16_t)lround(v / k); }
uint32_t u(double v, double k) { return (uint32_t)lround(v / k); }

constexpr int N = 10;
const char* const NAMES[N] = {"SmartShunt 500A", "Orion XS 1",  "Orion XS 2",  "Orion-Tr 18 A", "SuperPack 1",
                              "SuperPack 2",     "SuperPack 3", "SuperPack 4", "MPPT Stern",    "MPPT Sprayhood"};
const uint8_t TYPES[N] = {vble::REC_BATTERY_MONITOR, vble::REC_ORION_XS, vble::REC_ORION_XS, vble::REC_DCDC,
                          vble::REC_BMS,             vble::REC_BMS,      vble::REC_BMS,      vble::REC_BMS,
                          vble::REC_SOLAR,           vble::REC_SOLAR};
Pack packs[N];
// made the first time the demo runs, not kept in the chip's own memory from the start: over 4 kB
// goes to the PSRAM, and the internal memory is wanted for Bluetooth, WiFi and updates
vble::Decoded* decs = nullptr;

// a slow wobble, so the figures move a little like real ones
double wob(double t, double period, double size) { return size * sin(t * 6.2831853 / period); }

}  // namespace

int devices(uint32_t ms, scr::Dev* out, int max) {
  const double t = ms / 1000.0;
  const double c = fmod(t, 240);  // the round: 0-90 s at anchor, 90-170 s the engine, 170-240 s the sun
  const bool engine = c >= 90 && c < 170, sun = c >= 170;
  // the state of charge: down at anchor, up while charging
  double soc = c < 90 ? 78.0 - c / 90 * 1.6 : c < 170 ? 76.4 + (c - 90) / 80 * 2.4 : 78.8 - (c - 170) / 70 * 0.8;
  double pv1 = sun ? 168 + wob(t, 23, 14) : 9 + wob(t, 31, 2), pv2 = sun ? 92 + wob(t, 17, 8) : 4 + wob(t, 29, 1);
  double load = -9.6 + wob(t, 13, 0.8);
  double x1 = engine ? 21.3 + wob(t, 11, 0.4) : 0, x2 = engine ? 20.8 + wob(t, 9, 0.4) : 0;
  double vBat = 12.86 + soc * 0.006 + (engine ? 0.95 : sun ? 0.55 : 0);
  double solarA = (pv1 + pv2) * 0.97 / vBat;
  double a = load + x1 + x2 + solarA;
  double vStart = engine ? 14.08 + wob(t, 7, 0.02) : 12.71;

  for (int i = 0; i < N; i++) packs[i].clear();
  // SmartShunt: time to go, voltage, alarm, aux (the starter battery), current, consumed, SoC
  {
    Pack& p = packs[0];
    double ttg = a < -0.5 ? soc / 100 * 400 / -a * 60 : 0xFFFF;  // a 400 Ah bank, minutes
    p.put(0, 16, ttg > 65534 ? 0xFFFF : (uint32_t)ttg);
    p.put(16, 16, s16(vBat + a * 0.004, .01));
    p.put(32, 16, 0);
    p.put(48, 16, s16(vStart, .01));
    p.put(64, 2, 0);
    p.put(66, 22, (uint32_t)(int32_t)lround(a * 1000) & 0x3FFFFF);
    p.put(88, 20, u((100 - soc) / 100 * 400, .1));
    p.put(108, 10, u(soc, .1));
  }
  // Orion XS: state, error, out V and A, in V and A, off reason (0x80: the engine is off)
  for (int k = 0; k < 2; k++) {
    Pack& p = packs[1 + k];
    double io = k ? x2 : x1, vo = vBat + 0.05;
    p.put(0, 8, engine ? (c < 150 ? 3 : 4) : 0);
    p.put(8, 8, 0);
    p.put(16, 16, s16(engine ? vo : vBat, .01));
    p.put(32, 16, s16(io, .1));
    p.put(48, 16, u(vStart - (engine ? 0.15 : 0), .01));
    p.put(64, 16, u(engine ? io * vo / (vStart - 0.15) / 0.97 : 0, .1));
    p.put(80, 32, engine ? 0 : 0x80);
  }
  // Orion-Tr: state, error, in V, out V, off reason (it feeds the fridge circuit, always on)
  {
    Pack& p = packs[3];
    p.put(0, 8, 5);
    p.put(8, 8, 0);
    p.put(16, 16, u(vBat + a * 0.004 - 0.05, .01));  // the service battery as the SmartShunt has it, less the cable
    p.put(32, 16, s16(13.52, .01));
    p.put(48, 32, 0);
  }
  // SuperPack NG: error, TTG, V, A, I/O, alarms, SoC, consumed, temperature. Battery 3 warns
  // about its temperature in the sun, to show what a warning looks like.
  for (int k = 0; k < 4; k++) {
    Pack& p = packs[4 + k];
    bool hot = sun && k == 2;
    p.put(0, 8, 0);
    p.put(8, 16, 0xFFFF);
    p.put(24, 16, s16(vBat + a * 0.004 - k * 0.01, .01));
    p.put(40, 16, s16(a / 4 + (k - 1.5) * 0.1, .1));
    p.put(56, 2, 1), p.put(58, 2, 1), p.put(60, 2, 1), p.put(62, 2, 2);
    for (int j = 0; j < 9; j++) p.put(72 + 2 * j, 2, hot && j == 8 ? 2 : 1);
    p.put(90, 10, u(soc + (k - 1.5) * 0.6, .1));
    p.put(100, 20, u((100 - soc) / 100 * 200, .1));
    p.put(120, 7, (uint32_t)lround((hot ? 46 : 18 + k) + 40));
  }
  // solar chargers: state, error, V, A, today's yield, PV power, load (none)
  for (int k = 0; k < 2; k++) {
    Pack& p = packs[8 + k];
    double w = k ? pv2 : pv1;
    p.put(0, 8, sun ? (k ? 4 : 3) : 3);
    p.put(8, 8, 0);
    p.put(16, 16, s16(vBat + 0.02, .01));
    p.put(32, 16, s16(w * 0.97 / vBat, .1));
    p.put(48, 16, u(k ? 0.71 + c / 240 * 0.05 : 1.24 + c / 240 * 0.09, .01));
    p.put(64, 16, u(w, 1));
    p.put(80, 9, 0x1FF);
  }

  if (!decs) decs = new vble::Decoded[N];
  int n = max < N ? max : N;
  for (int i = 0; i < n; i++) {
    bool psu = false;
    vble::decode(TYPES[i], packs[i].b, 16, psu, decs[i]);
    scr::Dev& d = out[i];
    d = scr::Dev();
    d.name = NAMES[i];
    d.rt = TYPES[i];
    d.age = 400 + (ms / 7 + i * 311) % 1400;
    d.heard = d.age;
    d.rssi = (int8_t)(-56 - i * 3);
    d.dec = &decs[i];
    d.plain = packs[i].b;
    d.plainLen = 16;
    if (TYPES[i] == vble::REC_DCDC) d.charges = scr::CH_OTHER;  // the Orion-Tr: the bow thruster's battery
  }
  return n;
}

// ------------------------------------------------------------- history ----

namespace {

// One moment of the made-up boat: tod seconds into the day, day number (0, 1, …). Floats: the
// ESP32-S3 does them in hardware, doubles in software.
void moment(int32_t tod, int32_t day, float& load, float& eng, float& pv) {
  int hour = tod / 3600;
  load = hour >= 18 && hour < 23 ? -14 : hour >= 7 && hour < 18 ? -10 : -4;  // people on board
  load += 1.2f * sinf(tod / 900.0f);
  if (tod % 7200 < 60) load -= 55;  // a short heavy load now and then (the windlass, the kettle)
  eng = tod >= 8 * 3600 && tod < 9 * 3600 + 1800 ? 60 + 2 * sinf(tod / 300.0f) : 0;  // out of the bay at eight
  float up = (tod - 6 * 3600) / (14.0f * 3600);
  float peak = day % 5 == 3 ? 90 : 260;  // a cloudy day now and then
  if (up > 0 && up < 1) {
    float sn = sinf(3.14159265f * up);
    pv = peak * sn * sqrtf(sn);
    if ((tod / 600) % 7 == 2) pv *= 0.45f;  // a passing cloud
  } else {
    pv = 0;
  }
}

}  // namespace

void series(hist::Qty q, uint32_t rangeS, uint32_t unixNow, int cols, hist::Series& s) {
  if (cols > hist::MAX_COLS) cols = hist::MAX_COLS;
  s = hist::Series();
  s.cols = cols;
  struct Sums { float sum[hist::MAX_COLS], sum2[hist::MAX_COLS]; uint16_t n[hist::MAX_COLS], n2[hist::MAX_COLS]; };
  static Sums* m = nullptr;  // made the first time, like decs
  if (!m) m = new Sums;
  float *sum = m->sum, *sum2 = m->sum2;
  uint16_t *n = m->n, *n2 = m->n2;
  for (int i = 0; i < cols; i++) {
    s.has[i] = s.has2[i] = s.charging[i] = false;
    sum[i] = sum2[i] = 0, n[i] = n2[i] = 0;
  }
  if (!rangeS || cols <= 0) return;
  // now: the clock in Swedish winter time if known, else four in the afternoon. Three days
  // before the range, so the battery has settled (it is full most afternoons).
  const int32_t P = hist::PERIOD_S, SUB = 60, K = P / SUB;
  const int64_t now = unixNow ? (int64_t)unixNow + 3600 : 40 * 86400LL + 16 * 3600;
  const int64_t from = (now - rangeS - 3 * 86400LL) / P * P;
  float soc = 85;
  for (int64_t t0 = from; t0 + P <= now; t0 += P) {
    float aSum = 0, vSum = 0, eSum = 0, pSum = 0, sSum = 0, aMin = 1e9f, aMax = -1e9f, vMin = 1e9f, vMax = -1e9f;
    float eMax = 0, pMax = 0, ahIn = 0, ahOut = 0;
    for (int j = 0; j < K; j++) {
      int64_t t = t0 + j * SUB;
      int32_t day = (int32_t)(t / 86400), tod = (int32_t)(t % 86400);
      float load, eng, pv;
      moment(tod, day, load, eng, pv);
      float a = load + eng + pv / 13.2f;
      if (soc >= 99.5f && a > 0.8f) {  // full: the chargers hold back
        float over = a - 0.8f, sunA = pv / 13.2f, cut = over < sunA ? over : sunA;
        pv -= cut * 13.2f, a -= cut;
        if (a > 0.8f) eng -= a - 0.8f, a = 0.8f;
      }
      soc += a * SUB / 3600 / 400 * 100;  // a 400 Ah bank
      if (soc > 100) soc = 100;
      if (soc < 5) soc = 5;
      float v = 12.42f + soc / 100 * 0.86f + a * 0.004f + (eng > 1 ? 0.5f : 0);
      float start = eng > 1 ? 14.08f : 12.72f - (day % 3) * 0.01f;
      aSum += a, vSum += v, eSum += eng, pSum += pv, sSum += start;
      if (a < aMin) aMin = a;
      if (a > aMax) aMax = a;
      if (v < vMin) vMin = v;
      if (v > vMax) vMax = v;
      if (eng > eMax) eMax = eng;
      if (pv > pMax) pMax = pv;
      if (a > 0) ahIn += a * SUB / 3600;
      else ahOut -= a * SUB / 3600;
    }
    int64_t age = now - (t0 + P);
    if (age < 0 || age >= (int64_t)rangeS) continue;
    int x = cols - 1 - (int)(age * cols / rangeS);
    if (x < 0) x = 0;
    float val, lo, hi, val2 = NAN;
    switch (q) {
      case hist::Q_SOC: val = lo = hi = soc; break;
      case hist::Q_V: val = vSum / K, lo = vMin, hi = vMax, val2 = sSum / K; break;
      case hist::Q_A: val = aSum / K, lo = aMin, hi = aMax; break;
      case hist::Q_ENG: val = lo = eSum / K, hi = eMax; break;
      default: val = lo = pSum / K, hi = pMax; break;
    }
    if (!s.has[x]) s.lo[x] = lo, s.hi[x] = hi;
    if (lo < s.lo[x]) s.lo[x] = lo;
    if (hi > s.hi[x]) s.hi[x] = hi;
    s.has[x] = true;
    sum[x] += val, n[x]++;
    if (!s.any) s.min = lo, s.max = hi;
    if (lo < s.min) s.min = lo;
    if (hi > s.max) s.max = hi;
    s.any = true;
    if (!isnan(val2)) {
      s.has2[x] = true;
      sum2[x] += val2, n2[x]++;
      if (val2 < s.min) s.min = val2;
      if (val2 > s.max) s.max = val2;
    }
    float engAvg = eSum / K;
    if (engAvg >= 1) s.charging[x] = true, s.engS += P;
    s.engAh += engAvg * P / 3600;
    if (eMax > s.engPeak) s.engPeak = eMax;
    s.ahIn += ahIn, s.ahOut += ahOut;
    if (aMax > s.aPeakIn) s.aPeakIn = aMax;
    if (-aMin > s.aPeakOut) s.aPeakOut = -aMin;
    s.pvWh += pSum / K * P / 3600;
    if (pMax > s.pvPeak) s.pvPeak = pMax;
    if (!s.socAny) s.socMin = s.socMax = soc;
    if (soc < s.socMin) s.socMin = soc;
    if (soc > s.socMax) s.socMax = soc;
    s.socAny = true;
  }
  for (int i = 0; i < cols; i++) {
    if (n[i]) s.avg[i] = sum[i] / n[i];
    if (n2[i]) s.avg2[i] = sum2[i] / n2[i];
  }
}

}  // namespace demo
