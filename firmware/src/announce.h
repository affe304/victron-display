// What the voice says, as a list of clips (voice_ids.h). Plain C++, tested on a PC.
#pragma once
#include "screen_model.h"
#include "voice_ids.h"

namespace ann {

constexpr int MAX = 24;
struct Out {
  uint8_t ids[MAX];
  int n = 0;
  void add(uint8_t id) { if (n < MAX) ids[n++] = id; }
};

// Tap on the state of charge: "Battery at 78 percent. Engine charging, 42 amps."
void status(const scr::Dev* d, int n, Out& o);

// Called about once a second. Says a new fault or alarm once, and the state of charge when it
// falls below 30, 20 and 10 %. ready = the devices have had time to be heard after the start.
struct Watch {
  uint8_t code[16] = {};    // what was last said for each device (0 = nothing wrong)
  uint64_t key[16] = {};    // which device that was, so that a changed list starts afresh
  int8_t socStep = -1;      // -1: not known yet
  uint8_t alarmLevel = 0;   // the low state of charge alarm, %; 0 = off. Steps at or under it are left to the alarm.
  bool alarmOn = false, alarmAcked = false;
  uint32_t alarmAt = 0;     // when it last sounded
  uint8_t startLevel = 0;   // the starter battery's alarm, tenths of a volt; 0 = off
  bool startOn = false, startAcked = false;
  uint32_t startAt = 0, startBelow = 0;  // when it last sounded; since when it has been under the level
};
void watch(Watch& w, const scr::Dev* d, const uint64_t* macs, int n, bool ready, Out& o);

// Low state of charge: under w.alarmLevel a beep and "Alarm. Battery at 18 percent.", again every
// 5 minutes until acknowledge() (a tap on the screen). It ends 3 % over the level.
void socAlarm(Watch& w, const scr::Dev* d, int n, uint32_t now, bool ready, Out& o);
// The starter battery (the SmartShunt's aux input) under w.startLevel for a minute (not while the
// engine is cranked): a beep and "Alarm. Starter battery at 11 point 8 volts.", again every 5 minutes
// until acknowledge(). It ends 0.2 V over the level.
void startAlarm(Watch& w, const scr::Dev* d, int n, uint32_t now, bool ready, Out& o);
void acknowledge(Watch& w);  // both alarms

}  // namespace ann
