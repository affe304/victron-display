#include "voice.h"

#include <Arduino.h>
#include <math.h>
#include <ESP_I2S.h>
#include <LovyanGFX.hpp>

#include "voice_clips.h"

namespace {

constexpr int PIN_MCLK = 4, PIN_BCLK = 5, PIN_WS = 7, PIN_DOUT = 8, PIN_AMP = 1;
constexpr int I2C_PORT = 0, ES8311 = 0x18;
constexpr uint32_t RATE = 16000;

I2SClass i2s;
QueueHandle_t queue = nullptr;
bool ok = false, enabled = true;
uint8_t volume = 70;
volatile bool busy = false;
int16_t ulaw[256];

bool reg(uint8_t r, uint8_t v) { return (bool)lgfx::i2c::writeRegister8(I2C_PORT, ES8311, r, v, 0, 400000); }

// The codec as a DAC, slave on I2S, MCLK = 256 x 16 kHz = 4.096 MHz (ESPHome's es8311 values)
bool codecInit() {
  auto id = lgfx::i2c::readRegister8(I2C_PORT, ES8311, 0xFD, 400000);
  if (!id || id.value() != 0x83) return false;
  return reg(0x00, 0x1F) && reg(0x00, 0x00) &&
         reg(0x01, 0x3F) &&  // clocks from the MCLK pin, all on
         reg(0x02, 0x00) && reg(0x03, 0x10) && reg(0x04, 0x20) && reg(0x05, 0x00) && reg(0x06, 0x03) &&
         reg(0x07, 0x00) && reg(0x08, 0xFF) &&
         reg(0x09, 0x0C) && reg(0x0A, 0x0C) &&  // I2S, 16 bit
         reg(0x0D, 0x01) && reg(0x0E, 0x02) && reg(0x12, 0x00) && reg(0x13, 0x10) && reg(0x1C, 0x6A) &&
         reg(0x37, 0x08) && reg(0x00, 0x80) && reg(0x31, 0x00);
}

void setVolume() {
  // 0xBF = 0 dB, 0.5 dB a step: 10 % about -30 dB, 100 % +3 dB
  uint8_t v = (uint8_t)(0x83 + (0xC5 - 0x83) * (volume > 100 ? 100 : volume) / 100);
  reg(0x32, v);
}

void silence(int ms);

// Three short tones at 2 kHz, faded in and out so they do not click
void beep() {
  constexpr int TONE = RATE * 150 / 1000, FADE = RATE * 5 / 1000;
  int16_t buf[2 * 160];
  for (int k = 0; k < 3; k++) {
    for (int t0 = 0; t0 < TONE; t0 += 160) {
      for (int i = 0; i < 160; i++) {
        int t = t0 + i, edge = t < TONE - t ? t : TONE - t;
        float env = edge >= FADE ? 1.0f : edge < 0 ? 0.0f : (float)edge / FADE;
        int16_t v = (int16_t)(env * 14000 * sinf(6.2831853f * 2000 * t / RATE));
        buf[2 * i] = buf[2 * i + 1] = v;
      }
      i2s.write((const uint8_t*)buf, sizeof(buf));
    }
    silence(100);
  }
  silence(150);
}

void play(uint8_t id) {
  if (id == V_BEEP) return beep();
  if (id >= V_COUNT) return;
  const VoiceClip& c = VOICE_CLIPS[id];
  int16_t buf[2 * 256];
  for (uint32_t i = 0; i < c.len;) {
    int n = 0;
    for (; n < 256 && i < c.len; n++, i++) buf[2 * n] = buf[2 * n + 1] = ulaw[c.data[i]];
    i2s.write((const uint8_t*)buf, n * 4);
  }
}

void silence(int ms) {
  int16_t buf[2 * 160] = {};
  for (int i = 0; i < ms / 10; i++) i2s.write((const uint8_t*)buf, sizeof(buf));
}

void task(void*) {
  uint8_t id;
  for (;;) {
    if (xQueueReceive(queue, &id, portMAX_DELAY) != pdTRUE) continue;
    busy = true;
    digitalWrite(PIN_AMP, LOW);  // amplifier on
    silence(60);
    do {
      play(id);
      silence(70);  // a short pause between words
    } while (xQueueReceive(queue, &id, pdMS_TO_TICKS(250)) == pdTRUE);
    silence(80);
    digitalWrite(PIN_AMP, HIGH);  // off between messages: no hiss, less power
    busy = false;
  }
}

}  // namespace

bool voiceBegin() {
  pinMode(PIN_AMP, OUTPUT);
  digitalWrite(PIN_AMP, HIGH);
  for (int i = 0; i < 256; i++) {  // mu-law table
    double y = (i / 255.0) * 2 - 1;
    double x = (y < 0 ? -1 : 1) * (pow(256.0, fabs(y)) - 1) / 255.0;
    ulaw[i] = (int16_t)lround(x * 32000);
  }
  i2s.setPins(PIN_BCLK, PIN_WS, PIN_DOUT, -1, PIN_MCLK);
  if (!i2s.begin(I2S_MODE_STD, RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO)) return false;
  ok = codecInit();
  if (!ok) return false;
  setVolume();
  queue = xQueueCreate(32, 1);
  xTaskCreatePinnedToCore(task, "voice", 4096, nullptr, 2, nullptr, 1);
  return true;
}

bool voiceOk() { return ok; }

void voiceVolume(bool on, uint8_t percent) {
  enabled = on;
  volume = percent;
  if (ok) setVolume();
}

void voiceSay(const uint8_t* ids, int n, bool alarm) {
  if (!ok || !n || (!enabled && !alarm)) return;
  for (int i = 0; i < n; i++)
    if (enabled || ids[i] == V_BEEP) xQueueSend(queue, &ids[i], 0);  // voice off: only the beep
}

bool voiceBusy() { return busy || (queue && uxQueueMessagesWaiting(queue)); }
