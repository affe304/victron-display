// The demo mode: made-up devices and history, to show the display without a boat around it.
// Only the screen sees them. NMEA 2000, the Cerbo, the voice's warnings, the low state of charge
// alarm and the real history go on with the real devices.
#pragma once
#include <stdint.h>
#include "screen_model.h"
#include "history.h"

namespace demo {

// A SmartShunt, two Orion XS, an Orion-Tr, four SuperPack NG and two solar chargers. Their
// values go round every 4 minutes: at anchor, then the engine running, then the sun (and one
// SuperPack warning about its temperature). ms: millis(). Returns how many, at most max.
int devices(uint32_t ms, scr::Dev* out, int max);

// 30 days of a boat at anchor, in place of hist::series: the fridge and the lights, the engine
// every morning for an hour and a half, the sun most days. Anchored to the clock if it is known (unixNow).
void series(hist::Qty q, uint32_t rangeS, uint32_t unixNow, int cols, hist::Series& s);

}  // namespace demo
