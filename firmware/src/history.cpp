#include "history.h"

#include <math.h>
#include <string.h>

namespace hist {

uint8_t crc8(const uint8_t* p, size_t n) {
  uint8_t c = 0;
  while (n--) {
    c ^= *p++;
    for (int i = 0; i < 8; i++) c = c & 0x80 ? (uint8_t)(c << 1 ^ 0x07) : (uint8_t)(c << 1);
  }
  return c;
}

namespace {

constexpr uint32_t SECTOR = 4096, PER_SECTOR = SECTOR / sizeof(Rec);  // 102 records a sector

Flash* fl = nullptr;
uint32_t slots = 0;    // records that fit
uint32_t head = 0;     // the next slot to write
uint32_t lastSeq = 0;  // the newest record's seq; 0 = none yet
uint32_t stored = 0;   // records that can be read back

uint8_t cache[SECTOR];  // one sector, for reading many records
int32_t cached = -1;

uint32_t offsetOf(uint32_t slot) { return slot / PER_SECTOR * SECTOR + slot % PER_SECTOR * sizeof(Rec); }

bool good(const Rec& r) { return r.seq && r.seq != 0xFFFFFFFFu && r.crc == crc8((const uint8_t*)&r, sizeof(Rec) - 1); }

bool readRec(uint32_t slot, Rec& r) {
  int32_t sec = (int32_t)(slot / PER_SECTOR);
  if (sec != cached) {
    if (!fl->read((uint32_t)sec * SECTOR, cache, SECTOR)) return false;
    cached = sec;
  }
  memcpy(&r, cache + slot % PER_SECTOR * sizeof(Rec), sizeof(Rec));
  return true;
}

bool blank(uint32_t slot) {
  uint8_t b[sizeof(Rec)];
  if (!fl->read(offsetOf(slot), b, sizeof(b))) return false;
  for (uint8_t x : b)
    if (x != 0xFF) return false;
  return true;
}

void writeRec(Rec& r) {
  if (!fl || !slots) return;
  r.seq = lastSeq + 1;
  r.crc = crc8((const uint8_t*)&r, sizeof(Rec) - 1);
  uint32_t slot = head;
  // A new sector is erased first (the oldest records go). A slot that is not blank holds an
  // earlier owner's data: that sector is erased and started over.
  if (slot % PER_SECTOR == 0 || !blank(slot)) {
    uint32_t first = slot / PER_SECTOR * PER_SECTOR;
    if (slot != first) stored -= stored >= slot - first ? slot - first : stored;
    slot = first;
    fl->erase(slot / PER_SECTOR * SECTOR);
    fl->saveHead((int32_t)(slot / PER_SECTOR));
    if (stored > slots - PER_SECTOR) stored = slots - PER_SECTOR;
  }
  cached = -1;
  if (!fl->write(offsetOf(slot), &r, sizeof(r))) return;
  lastSeq = r.seq;
  head = (slot + 1) % slots;
  stored++;
}

// What feed() gathers for the current 5 minutes
struct Acc {
  bool started = false;
  uint32_t startMs = 0, lastMs = 0;
  double v = 0, a = 0, eng = 0, start = 0, pv = 0;
  uint32_t nv = 0, na = 0, neng = 0, nstart = 0, npv = 0;
  float vMin = 1e9f, vMax = -1e9f, aMin = 1e9f, aMax = -1e9f, engMax = -1e9f, pvMax = -1e9f;
  float soc = NAN;
  double ahIn = 0, ahOut = 0, pvWh = 0;
} acc;

uint16_t u16(double x) { return x < 0 ? 0 : x > 65535 ? 65535 : (uint16_t)lround(x); }
int16_t s16(double x) { return x < -32768 ? -32768 : x > 32767 ? 32767 : (int16_t)lround(x); }

}  // namespace

void begin(Flash* f) {
  fl = f;
  slots = f ? f->size() / SECTOR * PER_SECTOR : 0;
  head = 0;
  lastSeq = 0;
  stored = 0;
  cached = -1;
  acc = Acc();
  if (!slots) return;
  int32_t h = f->loadHead();
  if (h < 0 || (uint32_t)h * PER_SECTOR >= slots) return;  // nothing of ours yet: start at sector 0
  // From the first record of the head sector, as long as the numbers follow on (also into the
  // next sectors, should the head not have been saved after a new sector was started)
  uint32_t slot = (uint32_t)h * PER_SECTOR;
  Rec r;
  if (!readRec(slot, r) || !good(r)) {
    head = slot;  // the head sector was erased but nothing written: write there
    return;
  }
  uint32_t seq = r.seq;
  for (uint32_t k = 1; k <= slots; k++) {
    uint32_t s = (slot + k) % slots;
    Rec n;
    if (!readRec(s, n) || !good(n) || n.seq != seq + 1) {
      lastSeq = seq;
      head = s;
      break;
    }
    seq = n.seq;
  }
  // how many lie behind it, back to the first gap
  stored = 0;
  uint32_t want = lastSeq;
  for (uint32_t k = 1; k <= slots; k++) {
    uint32_t s = (head + slots - k) % slots;
    Rec o;
    if (!readRec(s, o) || !good(o) || o.seq != want) break;
    stored++;
    want--;
    if (!want) break;
  }
}

uint32_t count() { return stored; }

void feed(uint32_t ms, uint32_t unixNow, float soc, float v, float a, float eng, float start, float pv) {
  if (!acc.started) {
    acc = Acc();
    acc.started = true;
    acc.startMs = acc.lastMs = ms;
  }
  // Ah and Wh: the value times the time since the last call (at most 10 s, so a pause does not count)
  double dt = (ms - acc.lastMs) / 3600000.0;
  if (dt > 10.0 / 3600) dt = 10.0 / 3600;
  acc.lastMs = ms;
  if (!isnan(a)) {
    if (a > 0) acc.ahIn += a * dt;
    else acc.ahOut -= a * dt;
    acc.a += a, acc.na++;
    if (a < acc.aMin) acc.aMin = a;
    if (a > acc.aMax) acc.aMax = a;
  }
  if (!isnan(v)) {
    acc.v += v, acc.nv++;
    if (v < acc.vMin) acc.vMin = v;
    if (v > acc.vMax) acc.vMax = v;
  }
  if (!isnan(eng)) {
    acc.eng += eng, acc.neng++;
    if (eng > acc.engMax) acc.engMax = eng;
  }
  if (!isnan(pv)) {
    acc.pv += pv, acc.npv++, acc.pvWh += pv * dt;
    if (pv > acc.pvMax) acc.pvMax = pv;
  }
  if (!isnan(start)) acc.start += start, acc.nstart++;
  if (!isnan(soc)) acc.soc = soc;
  if (ms - acc.startMs < PERIOD_S * 1000) return;

  Rec r;
  memset(&r, 0, sizeof(r));
  r.time = unixNow;
  if (!isnan(acc.soc)) r.soc10 = u16(acc.soc * 10), r.has |= HAS_SOC;
  if (acc.nv) {
    r.v100 = u16(acc.v / acc.nv * 100), r.vMin100 = u16(acc.vMin * 100), r.vMax100 = u16(acc.vMax * 100);
    r.has |= HAS_V;
  }
  if (acc.na) {
    r.a10 = s16(acc.a / acc.na * 10), r.aMin10 = s16(acc.aMin * 10), r.aMax10 = s16(acc.aMax * 10);
    r.ahIn100 = u16(acc.ahIn * 100);
    r.ahOut100 = u16(acc.ahOut * 100);
    r.has |= HAS_A;
  }
  if (acc.neng) r.eng10 = s16(acc.eng / acc.neng * 10), r.engMax10 = s16(acc.engMax * 10), r.has |= HAS_ENG;
  if (acc.nstart) r.start100 = u16(acc.start / acc.nstart * 100), r.has |= HAS_START;
  if (acc.npv) r.pv = u16(acc.pv / acc.npv), r.pvMax = u16(acc.pvMax), r.pvWh10 = u16(acc.pvWh * 10), r.has |= HAS_PV;
  uint32_t next = acc.startMs + PERIOD_S * 1000;
  acc = Acc();
  acc.started = true;
  acc.startMs = next;
  acc.lastMs = ms;
  if (r.has) writeRec(r);  // nothing known at all (no devices): nothing to keep
}

void series(Qty q, uint32_t rangeS, uint32_t unixNow, int cols, Series& s) {
  if (cols > MAX_COLS) cols = MAX_COLS;
  if (cols < 0) cols = 0;
  s = Series();
  s.cols = cols;
  static float sum[MAX_COLS], sum2[MAX_COLS];  // static: kept off the small stack
  static uint16_t n[MAX_COLS], n2[MAX_COLS];
  for (int i = 0; i < cols; i++) {
    s.has[i] = s.has2[i] = s.charging[i] = false;
    sum[i] = sum2[i] = 0;
    n[i] = n2[i] = 0;
  }
  if (!fl || !stored || !rangeS || !cols) return;
  uint32_t want = lastSeq;
  for (uint32_t k = 1; k <= stored; k++) {
    Rec r;
    uint32_t slot = (head + slots - k) % slots;
    if (!readRec(slot, r) || !good(r) || r.seq != want) break;
    want--;
    // How old: by the clock when both times are known, else by counting records (5 minutes each,
    // as if there had been no pause)
    uint32_t age = (k - 1) * PERIOD_S;
    // (a record up to 5 minutes ahead of the clock, after the clock was put back a little: now)
    if (unixNow && r.time && r.time <= unixNow + PERIOD_S) age = r.time > unixNow ? 0 : unixNow - r.time;
    if (age >= rangeS) break;
    int x = cols - 1 - (int)((uint64_t)age * cols / rangeS);
    if (x < 0) x = 0;
    float val = NAN, val2 = NAN, vlo = NAN, vhi = NAN;  // the average, and the lowest and highest second
    switch (q) {
      case Q_SOC: if (r.has & HAS_SOC) val = vlo = vhi = r.soc10 / 10.0f; break;
      case Q_V:
        if (r.has & HAS_V) val = r.v100 / 100.0f, vlo = r.vMin100 / 100.0f, vhi = r.vMax100 / 100.0f;
        if (r.has & HAS_START) val2 = r.start100 / 100.0f;
        break;
      case Q_A: if (r.has & HAS_A) val = r.a10 / 10.0f, vlo = r.aMin10 / 10.0f, vhi = r.aMax10 / 10.0f; break;
      case Q_ENG: if (r.has & HAS_ENG) val = r.eng10 / 10.0f, vlo = val, vhi = r.engMax10 / 10.0f; break;
      default: if (r.has & HAS_PV) val = r.pv, vlo = val, vhi = r.pvMax; break;
    }
    if (!isnan(val)) {
      if (!s.has[x]) s.lo[x] = vlo, s.hi[x] = vhi;
      if (vlo < s.lo[x]) s.lo[x] = vlo;
      if (vhi > s.hi[x]) s.hi[x] = vhi;
      s.has[x] = true;
      sum[x] += val, n[x]++;
      if (!s.any) s.min = vlo, s.max = vhi;
      if (vlo < s.min) s.min = vlo;
      if (vhi > s.max) s.max = vhi;
      s.any = true;
    }
    if (!isnan(val2)) {
      s.has2[x] = true;
      sum2[x] += val2, n2[x]++;
      if (!s.any) s.min = s.max = val2;
      if (val2 < s.min) s.min = val2;
      if (val2 > s.max) s.max = val2;
      s.any = true;
    }
    if ((r.has & HAS_ENG) && r.eng10 >= 10) {  // 1 A or more: the engine charged
      s.charging[x] = true;
      s.engS += PERIOD_S;
    }
    if (r.has & HAS_ENG) {
      s.engAh += r.eng10 / 10.0f * PERIOD_S / 3600;
      if (r.engMax10 / 10.0f > s.engPeak) s.engPeak = r.engMax10 / 10.0f;
    }
    if (r.has & HAS_A) {
      s.ahIn += r.ahIn100 / 100.0f, s.ahOut += r.ahOut100 / 100.0f;
      if (r.aMax10 / 10.0f > s.aPeakIn) s.aPeakIn = r.aMax10 / 10.0f;
      if (-r.aMin10 / 10.0f > s.aPeakOut) s.aPeakOut = -r.aMin10 / 10.0f;
    }
    if (r.has & HAS_PV) {
      s.pvWh += r.pvWh10 / 10.0f;
      if (r.pvMax > s.pvPeak) s.pvPeak = r.pvMax;
    }
    if (r.has & HAS_SOC) {
      float soc = r.soc10 / 10.0f;
      if (!s.socAny) s.socMin = s.socMax = soc;
      if (soc < s.socMin) s.socMin = soc;
      if (soc > s.socMax) s.socMax = soc;
      s.socAny = true;
    }
    if (!want) break;
  }
  for (int i = 0; i < cols; i++) {
    if (n[i]) s.avg[i] = sum[i] / n[i];
    if (n2[i]) s.avg2[i] = sum2[i] / n2[i];
  }
}

}  // namespace hist
