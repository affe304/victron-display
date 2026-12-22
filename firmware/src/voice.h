// The board's speaker: ES8311 codec (I2C 0x18, on the touch screen's bus) and I2S, 16 kHz.
// FNK0104S pins (Freenove's own example): MCLK 4, BCLK 5, WS 7, DOUT 8, amplifier on GPIO 1 (low = on).
#pragma once
#include <stdint.h>

bool voiceBegin();   // after the screen, which starts the I2C bus
bool voiceOk();      // the codec answered
void voiceVolume(bool on, uint8_t percent);
// Queued. alarm: the beep sounds even when the voice is switched off (the words do not).
void voiceSay(const uint8_t* ids, int n, bool alarm = false);
bool voiceBusy();
