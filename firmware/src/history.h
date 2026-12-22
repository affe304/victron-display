// History, like Victron's VRM: a record every 5 minutes in the flash area that was meant for a file
// system (3.4 MB, about 10 months), and what the history page draws from it. Plain C++: the flash is
// reached through Flash, so test/test_history.cpp runs it all on a PC.
#pragma once
#include <stddef.h>
#include <math.h>
#include <stdint.h>

namespace hist {

constexpr uint32_t PERIOD_S = 300;  // one record every 5 minutes

enum : uint8_t { HAS_SOC = 1, HAS_V = 2, HAS_A = 4, HAS_ENG = 8, HAS_START = 16, HAS_PV = 32 };

// One record: the average of each value over its 5 minutes, and the lowest and highest second
// where a short peak matters (a current, the engine, the sun), so that no peak is lost.
struct Rec {            // 40 bytes in flash
  uint32_t seq;         // 1, 2, 3 …; all 0xFF = not written
  uint32_t time;        // unix seconds at its end; 0 = the clock was not known
  uint16_t soc10;       // service battery state of charge at the end, 0.1 %
  uint16_t v100, vMin100, vMax100;  // service battery, 0.01 V
  int16_t a10, aMin10, aMax10;      // its current, 0.1 A, + charging
  int16_t eng10, engMax10;          // engine charging (all Orion XS), 0.1 A
  uint16_t start100;    // starter battery, 0.01 V
  uint16_t pv, pvMax;   // solar power (all solar chargers), W
  uint16_t pvWh10;      // solar energy in these 5 minutes, 0.1 Wh
  uint16_t ahIn100;     // Ah into the service battery in these 5 minutes, 0.01 Ah
  uint16_t ahOut100;    // and out of it
  uint8_t has;          // HAS_… bits
  uint8_t crc;          // over the 39 bytes before it
};
static_assert(sizeof(Rec) == 40, "a record is 40 bytes");

// The storage: the ESP32's partition, or memory in the PC test. Sectors of 4096 bytes.
struct Flash {
  virtual uint32_t size() = 0;
  virtual bool read(uint32_t off, void* p, size_t n) = 0;
  virtual bool write(uint32_t off, const void* p, size_t n) = 0;
  virtual bool erase(uint32_t off) = 0;  // the sector at off
  // Where the newest records are (a sector number), kept elsewhere (NVS) so that a start never
  // has to trust what an earlier owner left in the partition. -1: nothing written yet.
  virtual int32_t loadHead() = 0;
  virtual void saveHead(int32_t sector) = 0;
};

void begin(Flash* f);
uint32_t count();  // records stored (up to what fits)

// Every second or so, with what is known now: NAN for a value that is not. unixNow 0: no clock.
void feed(uint32_t ms, uint32_t unixNow, float soc, float v, float a, float eng, float start, float pv = NAN);

enum Qty : uint8_t { Q_SOC, Q_V, Q_A, Q_ENG, Q_PV, Q_COUNT };
constexpr int MAX_COLS = 480;

// One quantity over a time range, one column per pixel; the newest at the right.
struct Series {
  int cols = 0;
  bool has[MAX_COLS];
  float lo[MAX_COLS], hi[MAX_COLS], avg[MAX_COLS];
  bool has2[MAX_COLS];
  float avg2[MAX_COLS];      // the starter battery, in the volts graph
  bool charging[MAX_COLS];   // the engine charged then
  bool any = false;
  float min = 0, max = 0;    // of the quantity over the range
  float socMin = 0, socMax = 0;
  bool socAny = false;
  float ahIn = 0, ahOut = 0;  // into and out of the service battery
  float engAh = 0;            // from the engine
  uint32_t engS = 0;          // the engine charged this long
  float engPeak = 0;          // its highest current
  float aPeakIn = 0, aPeakOut = 0;  // the service battery's highest charging and discharging current
  float pvWh = 0, pvPeak = 0; // the sun
};
void series(Qty q, uint32_t rangeS, uint32_t unixNow, int cols, Series& s);

uint8_t crc8(const uint8_t* p, size_t n);

}  // namespace hist
