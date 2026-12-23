// What the screen shows, worked out from the decoded values. Plain C++ without Arduino,
// so it is tested on a PC (test/test_screen.cpp). Texts are English; lang.cpp has Swedish.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "victron_ble.h"

namespace scr {

enum : uint8_t { LANG_EN, LANG_SV, LANG_FI, LANG_COUNT };
extern uint8_t lang;          // the screen's language
const char* tr(const char* en);  // English text in the chosen language (lang.cpp)
const char* langName(uint8_t l);  // "English", "Svenska", "Suomi"

constexpr uint32_t NEVER = 0xFFFFFFFF;
constexpr uint32_t LIVE_MS = 20000;  // values older than this are not shown as current

struct Dev {
  const char* name = "";  // the user's name, or the product, or the MAC address
  uint8_t rt = 0;         // Victron record type, 0 = not known yet
  uint32_t age = NEVER;   // ms since the last decoded values
  uint32_t heard = NEVER; // ms since anything was heard from it
  bool wrongKey = false, readoutOff = false;
  int8_t rssi = 0;
  const vble::Decoded* dec = nullptr;  // null: no values yet
  const uint8_t* plain = nullptr;      // decrypted payload, for the BMS bit fields
  uint8_t plainLen = 0;
  uint8_t works = 0;  // an Orion-Tr: how it is connected as the user chose it (TrWay), 0 automatic
  uint8_t guess = 0;  // and as the voltages have shown it (TrWay), 0 not known yet
};

enum Level : uint8_t { L_OK, L_INFO, L_WARN, L_BAD };

// Number with a decimal comma and a real minus sign. "–" when not valid.
void fmt(char* out, size_t n, bool valid, double v, int decimals, const char* unit);
// Value from the decoded record, or false
bool get(const Dev& d, const char* path, double& v);
bool live(const Dev& d);

const char* stateText(int state);             // charger state (VE.Direct)
void chargerError(char* out, size_t n, int code);   // "Fel 17: Laddaren är för varm"
void offReason(char* out, size_t n, uint32_t reason); // "Motorn är av"
void bmsError(char* out, size_t n, int code);       // "E-B44 Säkerhetsspärr …"

// Battery (BMS record): what is wrong, most important first
struct BatState {
  Level level;
  char head[32];   // short, to the right of the name: "OK", "Fel", "Larm", "Hörs inte"
  char line[128];  // the message, or the values when all is well
};
BatState battery(const Dev& d, uint32_t now_unused = 0);

// The Orion XS chargers together (charging while the engine runs)
struct Motor {
  int units = 0, liveUnits = 0;
  bool charging = false, engineOff = false;
  bool hasA = false, hasW = false, hasIn = false;
  double amps = 0, watts = 0, inV = 0;
  double unitAmps[4] = {};  // each live unit's current, for "21,3 + 20,7 A"
  int unitN = 0;
  char state[48] = "";
  char problem[96] = "";
  Level level = L_OK;
};
Motor motor(const Dev* d, int n);

// All solar chargers together, for the solar page
struct Solar {
  int units = 0, liveUnits = 0;
  bool charging = false;
  bool hasW = false, hasYield = false, hasA = false;
  double watts = 0, yieldKWh = 0, amps = 0;  // PV power, today's yield, current to the battery
  char state[48] = "";
  char problem[96] = "";
  Level level = L_OK;
};
Solar solar(const Dev* d, int n);

// One charger on the Laddare page
struct Charger {
  Level level;
  char state[32];
  char values[96];
  char note[96];
};
Charger charger(const Dev& d);

// SmartShunt: state of charge for the main page
struct Shunt {
  bool found = false, valid = false;
  double soc = 0;
  bool hasV = false, hasA = false;  // the bank's voltage and current (negative: discharging)
  double volts = 0, amps = 0;
  bool hasTtg = false;              // time to go while discharging, in seconds
  double ttg = 0;
  bool hasAh = false;               // consumed since full, negative
  double ah = 0;
  bool hasStarter = false;          // the aux input, when it is set to the starter battery
  double starterV = 0;
  Level level = L_OK;
  char note[64] = "";
};
Shunt shunt(const Dev* d, int n);

// The time to go, calmer. The SmartShunt's own figure follows the current within its averaging
// time (3 minutes from the factory, set in VictronConnect), so a fridge going on and off still
// moves it by hours. Here it is smoothed as a rate (1 / time to go, which goes with the current)
// over tauS seconds. update() once a second or so: has = the SmartShunt gives a time to go now;
// returns the calm figure in seconds, or NAN. A pause of up to 2 minutes (a moment of charging)
// keeps the smoothing; after a longer one it starts over from the SmartShunt's figure.
struct TtgCalm {
  double rate = 0;
  uint32_t at = 0, lostAt = 0;  // lostAt: no time to go since then (a short charge, a cloud passing)
  bool on = false;
  double update(bool has, double ttgS, uint32_t ms, double tauS = 300);
};
// Rounded the more the longer it is, so the figure does not tick all the time: to the minute under
// an hour, 5 minutes under 10 hours, 15 minutes under 2 days, whole hours after that
double ttgRounded(double sec);

bool isCharger(uint8_t rt);

// One row of the device list (like the Cerbo's): a short state on the right, details below
struct Summary {
  Level level;
  char head[40];
  char line[128];
};
Summary summary(const Dev& d);

// ---- the Orion-Tr Smart: it sends no current, only its input and output voltages. How it is
// connected says whether what it takes is part of Loads on the overview, or missing from them.
enum TrWay : uint8_t {
  TR_AUTO,     // as the voltages show
  TR_LOAD,     // takes from the service battery (on the SmartShunt's side): part of Loads
  TR_CHARGER,  // charges the service battery (from the starter battery): Loads shows that much too little
  TR_OTHER,    // not on the service battery (from the starter battery to another one)
  TR_BOW,      // charges the bow thruster battery from the service battery: part of Loads, as TR_LOAD
};
// The way that counts: the user's choice, else the guess, else as from the service battery. TR_BOW
// is chosen only: the voltages cannot tell a bow thruster battery from anything else it may feed.
uint8_t trWay(const Dev& d);
// Charging or giving power now (bulk, absorption, float, equalize, power supply)
bool trRunning(const Dev& d);
// The evidence, a second at a time: the input voltage next to the service battery's and the starter
// battery's, the output next to the service battery's. Only when the two batteries differ by 0.3 V
// or more (the engine off), as they are alike while the engine charges both.
struct TrGuess {
  int16_t from = 0;  // > 0: from the service battery, < 0: from the starter battery
  int16_t to = 0;    // > 0: its output is at the service battery's voltage while it charges
  void add(double in, double out, bool charging, bool hasSvc, double svc, bool hasStart, double start);
  uint8_t way() const;  // TrWay, TR_AUTO while not known
};

}  // namespace scr
