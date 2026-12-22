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
};
void watch(Watch& w, const scr::Dev* d, const uint64_t* macs, int n, bool ready, Out& o);

}  // namespace ann
