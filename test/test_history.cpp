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
    // the ring going round in a small flash: 4 sectors = 680 records
    Mem m(4);
    hist::begin(&m);
    run(5 * 1000, 50, 50, 0, 0);  // 1000 records
    CHECK(hist::count() >= 680 - 170 && hist::count() <= 680);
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
  printf("history: %d passed, %d failed\n", ok, bad);
  return bad != 0;
}
