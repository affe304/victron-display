// The history on a PC: records into memory "flash", a restart, the ring going round, and what the
// history page gets.  g++ -std=c++17 -Ifirmware/src test/test_history.cpp firmware/src/history.cpp
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <vector>
#include "history.h"

static int ok = 0, bad = 0;
#define CHECK(c) do { if (c) ok++; else { bad++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

struct Mem : hist::Flash {
  std::vector<uint8_t> b;
  int32_t headSec = -1;
  int erases = 0;
  explicit Mem(size_t sectors) : b(sectors * 4096, 0xFF) {}
  uint32_t size() override { return b.size(); }
  bool read(uint32_t o, void* p, size_t n) override { memcpy(p, &b[o], n); return true; }
  bool write(uint32_t o, const void* p, size_t n) override {  // like flash: bits only go 1 -> 0
    for (size_t i = 0; i < n; i++) b[o + i] &= ((const uint8_t*)p)[i];
    return true;
  }
  bool erase(uint32_t o) override { memset(&b[o / 4096 * 4096], 0xFF, 4096); erases++; return true; }
  int32_t loadHead() override { return headSec; }
  void saveHead(int32_t s) override { headSec = s; }
};

// feeds a second at a time for the given minutes, with a SoC that goes from soc0 to soc1
static uint32_t T = 0, U = 1700000000;
static void run(int minutes, float soc0, float soc1, float a, float eng, bool clock = true) {
  for (int s = 0; s < minutes * 60; s++) {
    float soc = soc0 + (soc1 - soc0) * s / (minutes * 60.0f);
    hist::feed(T, clock ? U : 0, soc, 13.0f, a, eng, 12.6f);
    T += 1000, U += 1;
  }
  hist::feed(T, clock ? U : 0, soc1, 13.0f, a, eng, 12.6f);  // the last second: the record is written
}

int main() {
  {
    Mem m(864);  // like the real partition
    hist::begin(&m);
    CHECK(hist::count() == 0);
    run(60, 80, 70, -10, 0);  // an hour discharging at 10 A
    CHECK(hist::count() == 12);
    hist::Series s;
    hist::series(hist::Q_SOC, 24 * 3600, U, 440, s);
    CHECK(s.any && s.socMin > 69 && s.socMin < 71.5 && s.socMax > 78 && s.socMax <= 80);
    CHECK(fabs(s.ahOut - 10) < 0.3 && s.ahIn < 0.01);  // 10 A for an hour
    int cols = 0;
    for (int i = 0; i < 440; i++) cols += s.has[i];
    CHECK(cols == 12 && s.has[439]);  // the newest at the right
    run(60, 70, 85, 30, 40);          // an hour with the engine charging
    hist::series(hist::Q_A, 24 * 3600, U, 440, s);
    CHECK(fabs(s.ahIn - 30) < 0.5 && s.engS == 12 * 300 && fabs(s.engAh - 40) < 0.5);
    CHECK(s.charging[439] && s.max > 29 && s.min < -9);
    hist::series(hist::Q_V, 24 * 3600, U, 440, s);
    CHECK(s.has2[439] && fabs(s.avg2[439] - 12.6f) < 0.01 && fabs(s.avg[439] - 13.0f) < 0.01);
    // a restart finds everything again and goes on numbering
    hist::begin(&m);
    CHECK(hist::count() == 24);
    run(10, 85, 84, -1, 0);
    CHECK(hist::count() == 26);
    hist::series(hist::Q_SOC, 3600, U, 440, s);  // the last hour only: 12 records
    cols = 0;
    for (int i = 0; i < 440; i++) cols += s.has[i];
    CHECK(cols == 12);
    // without a clock: counted backwards, 5 minutes a record
    hist::series(hist::Q_SOC, 3600, 0, 440, s);
    cols = 0;
    for (int i = 0; i < 440; i++) cols += s.has[i];
    CHECK(cols == 12);
  }
  {
    // the ring going round in a small flash: 4 sectors = 408 records
    Mem m(4);
    hist::begin(&m);
    run(5 * 1000, 50, 50, 0, 0);  // 1000 records
    CHECK(hist::count() >= 408 - 102 && hist::count() <= 408);
    uint32_t c = hist::count();
    hist::begin(&m);
    CHECK(hist::count() == c);
    hist::Series s;
    hist::series(hist::Q_SOC, 30 * 24 * 3600, U, 440, s);
    CHECK(s.any && fabs(s.socMin - 50) < 0.1);
  }
  {
    // an earlier owner's data in the partition is never read as ours
    Mem m(864);
    for (size_t i = 0; i < m.b.size(); i++) m.b[i] = (uint8_t)(i * 37 + 11);
    hist::begin(&m);
    CHECK(hist::count() == 0);
    run(30, 60, 60, -2, 0);
    CHECK(hist::count() == 6);
    hist::begin(&m);
    CHECK(hist::count() == 6);
  }
  {
    // a short peak is kept: 10 seconds of 60 A in 5 minutes of nothing, and the sun
    Mem m(864);
    hist::begin(&m);
    for (int i = 0; i < 300; i++) {
      float eng = i >= 100 && i < 110 ? 60.0f : 0.0f, a = eng - 5, pv = i < 150 ? 200.0f : 400.0f;
      hist::feed(T, U, 70, 12.8f - (a < 0 ? 0.0f : 0.0f) + (eng > 0 ? 1.2f : 0.0f), a, eng, 12.7f, pv);
      T += 1000, U += 1;
    }
    hist::feed(T, U, 70, 12.8f, -5, 0, 12.7f, 400);
    CHECK(hist::count() == 1);
    hist::Series s;
    hist::series(hist::Q_ENG, 3600, U, 400, s);
    CHECK(fabs(s.engPeak - 60) < 0.1 && s.max > 59 && s.has[399] && fabs(s.hi[399] - 60) < 0.1 && s.avg[399] < 3);
    hist::series(hist::Q_A, 3600, U, 400, s);
    CHECK(fabs(s.aPeakIn - 55) < 0.1 && fabs(s.aPeakOut - 5) < 0.1);
    hist::series(hist::Q_V, 3600, U, 400, s);
    CHECK(fabs(s.max - 14.0f) < 0.02 && fabs(s.min - 12.7f) < 0.02);  // the highest second, and the starter battery
    hist::series(hist::Q_PV, 3600, U, 400, s);
    CHECK(fabs(s.pvPeak - 400) < 1 && fabs(s.pvWh - (200 * 150 + 400 * 150) / 3600.0f) < 1);
    // the clock put back two minutes (a correction from the internet): the newest record is a little
    // ahead of it, and is still shown as now, not as 136 years ago (which emptied the graph)
    hist::series(hist::Q_PV, 3600, U - 120, 400, s);
    CHECK(s.any && s.has[399]);
  }
  {  // no flash area at all
    hist::begin(nullptr);
    CHECK(hist::count() == 0);
    hist::feed(T, U, 70, 12.8f, -5, 0, 12.7f);
    hist::Series s;
    hist::series(hist::Q_SOC, 3600, U, 400, s);
    CHECK(!s.any);
  }
  printf("history: %d passed, %d failed\n", ok, bad);
  return bad != 0;
}
