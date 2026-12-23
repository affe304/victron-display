// The voice's clips. Clips 0-100 are the numbers; after them come these phrases.
// tools/make_voice.py reads this list and records every phrase (English).
#pragma once
#include <stdint.h>

#define VOICE_PHRASES(X)                                              \
  X(V_BATTERY_AT, "Battery at")                                       \
  X(V_PERCENT, "percent.")                                            \
  X(V_ENGINE_CHARGING, "Engine charging,")                            \
  X(V_AMPS, "amps.")                                                  \
  X(V_ENGINE_OFF, "The engine is off.")                               \
  X(V_NO_SHUNT, "The battery monitor is not heard.")                  \
  X(V_WARNING, "Warning.")                                            \
  X(V_ALARM, "Alarm.")                                                \
  X(V_ERROR, "Error.")                                                \
  X(V_BATTERY, "Battery")                                             \
  X(V_CHARGER, "Charger")                                             \
  X(V_NOT_HEARD, "is not heard.")                                     \
  X(V_WRONG_KEY, "has the wrong key.")                                \
  X(V_LOW_CELL, "low cell voltage.")                                  \
  X(V_HIGH_CURRENT, "high current.")                                  \
  X(V_HIGH_BMS_TEMP, "the battery management system is too hot.")     \
  X(V_CONTACTOR, "contactor fault.")                                  \
  X(V_CELLS_LOST, "lost contact with the cells.")                     \
  X(V_LOAD_WILL, "the load will be disconnected.")                    \
  X(V_LOAD_OFF, "the load is disconnected.")                          \
  X(V_LOW_SOC, "low state of charge.")                                \
  X(V_LOW_BANK, "low bank voltage.")                                  \
  X(V_HIGH_TEMP, "the battery is too hot.")                           \
  X(V_DISCHARGE_OFF, "discharging is switched off.")                  \
  X(V_SAFETY_LOCK, "safety lock. Check the cell voltages.")           \
  X(V_HW_ERROR, "hardware error.")                                    \
  X(V_HIGH_CELL, "high cell voltage.")                                \
  X(V_PRECHARGE, "pre-charge error.")                                 \
  X(V_EXT_DISCONNECT, "external disconnect signal.")                  \
  X(V_SEE_APP, "check Victron Connect.")                              \
  X(V_CHARGER_FAULT, "has a fault. Check Victron Connect.")         \
  X(V_STARTER_AT, "Starter battery at")                              \
  X(V_POINT, "point")                                                \
  X(V_VOLTS, "volts.")

#define VOICE_ENUM(id, text) id,
enum VoiceId : uint8_t { V_NUM_LAST = 100, VOICE_PHRASES(VOICE_ENUM) V_COUNT };
constexpr uint8_t V_BEEP = 250;  // not a clip: three short tones, made in voice.cpp (an alarm)
static_assert(V_COUNT < V_BEEP, "the beep's number must stay free");
#undef VOICE_ENUM
