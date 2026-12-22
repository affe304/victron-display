#include "screen.h"

#include <Arduino.h>

namespace screen {
namespace {

// The FNK0104S's own wiring (the same values as in the working remote control firmware):
//   LCD  SCLK 12, MOSI 11, MISO 13, CS 10, DC 46, backlight 45, reset on the board's reset
//   Touch FT6336U  SDA 16, SCL 15, RST 18, INT 17, address 0x38
class Panel : public lgfx::LGFX_Device {
  lgfx::Panel_ST7796 panel;
  lgfx::Bus_SPI bus;
  lgfx::Touch_FT5x06 touch;
  lgfx::Light_PWM light;

 public:
  Panel() {
    {
      auto c = bus.config();
      c.spi_host = SPI2_HOST;
      c.spi_mode = 0;
      c.freq_write = 40000000;
      c.freq_read = 16000000;
      c.spi_3wire = false;
      c.use_lock = true;
      c.dma_channel = SPI_DMA_CH_AUTO;
      c.pin_sclk = 12;
      c.pin_mosi = 11;
      c.pin_miso = 13;
      c.pin_dc = 46;
      bus.config(c);
      panel.setBus(&bus);
    }
    {
      auto c = panel.config();
      c.pin_cs = 10;
      c.pin_rst = -1;
      c.pin_busy = -1;
      c.panel_width = 320;
      c.panel_height = 480;
      c.offset_rotation = 0;
      c.readable = true;
      c.invert = true;
      c.rgb_order = false;
      c.dlen_16bit = false;
      c.bus_shared = false;
      panel.config(c);
    }
    {
      auto c = light.config();
      c.pin_bl = 45;
      c.invert = false;
      c.freq = 20000;
      c.pwm_channel = 7;
      light.config(c);
      panel.setLight(&light);
    }
    {
      auto c = touch.config();
      c.x_min = 0;
      c.x_max = 319;
      c.y_min = 0;
      c.y_max = 479;
      c.pin_int = 17;
      c.pin_rst = 18;
      c.bus_shared = false;
      c.offset_rotation = 0;
      c.i2c_port = 0;
      c.i2c_addr = 0x38;
      c.pin_sda = 16;
      c.pin_scl = 15;
      c.freq = 400000;
      touch.config(c);
      panel.setTouch(&touch);
    }
    setPanel(&panel);
  }
};

Panel lcd;
LGFX_Sprite frame(&lcd);
bool useFrame = false;  // false: no PSRAM for a whole frame, draw straight on the panel
Ui ui;
bool dirty = true, wasTouched = false, flipped = false;
bool asleep = false;     // the screen saver: backlight off until a touch
uint8_t shownBright = 0;
uint32_t lastDraw = 0, lastTouch = 0, lastPulse = 0;
uint32_t lastActive = 0;  // last touch, or wake()

void apply() {
  if (asleep) return;
  if (ui.bright != shownBright) {
    shownBright = ui.bright;
    lcd.setBrightness((uint16_t)ui.bright * 255 / 100);
  }
  if (ui.flip != flipped) {
    flipped = ui.flip;
    lcd.setRotation(flipped ? 3 : 1);
  }
}

}  // namespace

void begin(uint8_t bright, bool flip, bool voice, uint8_t volume, bool night, uint8_t sleepMin,
           uint8_t idleTenths, uint8_t alarmSoc) {
  ui.alarmSoc = alarmSoc;
  ui.night = night;
  ui.sleepMin = sleepMin;
  ui.idleTenths = idleTenths ? idleTenths : 10;
  ui.bright = bright < 5 ? 5 : bright > 100 ? 100 : bright;
  ui.flip = flip;
  ui.voice = voice;
  ui.volume = volume;
  lcd.init();
  flipped = ui.flip;
  lcd.setRotation(flipped ? 3 : 1);  // landscape 480 x 320
  apply();
  loadFonts();
  lastActive = millis();
  frame.setColorDepth(16);
  frame.setPsram(true);
  useFrame = frame.createSprite(W, H) != nullptr;
}

void message(const char* line) {
  if (useFrame) {
    splash(frame, line, ui.night);
    frame.pushSprite(0, 0);
  } else {
    splash(lcd, line, ui.night);
  }
}

void service(const scr::Dev* d, int n, Info& in, const Actions& a) {
  int32_t x, y;
  bool t = lcd.getTouch(&x, &y);
  uint32_t now = millis();
  bool tap = t && !wasTouched;
  wasTouched = t;
  if (t) lastActive = now;
  if (asleep) {
    if (!tap) return;  // dark: nothing to draw
    wake();            // the touch that wakes the screen presses nothing
    lastTouch = now;
    return;
  }
  if (ui.sleepMin && now - lastActive > ui.sleepMin * 60000UL) {
    asleep = true;
    lcd.setBrightness(0);
    shownBright = 0;
    ui.page = P_HOME;  // it wakes on the overview
    ui.view = V_LIST;
    ui.msg[0] = 0;
    return;
  }
  if (tap && now - lastTouch > 200) {
    lastTouch = now;
    bool changed = press(ui, x, y, d, n, in, a);
    apply();
    // An action may have added or removed a device, and then d points to old data. Draw on the
    // next call, when main has made a new list.
    if (changed) {
      dirty = true;
      return;
    }
  }
  if (dirty || now - lastDraw >= 500) {
    dirty = false;
    lastDraw = lastPulse = now;
    if (useFrame) {
      draw(frame, ui, d, n, in, now);
      frame.pushSprite(0, 0);
    } else {
      lcd.startWrite();
      draw(lcd, ui, d, n, in, now);
      lcd.endWrite();
    }
    return;
  }
  // between the full pictures: only the pulsing "Engine charging", about 16 times a second
  if (pulsing() && now - lastPulse >= 60) {
    lastPulse = now;
    int px, py, pw, ph;
    if (useFrame) {
      drawPulse(frame, now, px, py, pw, ph);
      lcd.setClipRect(px, py, pw, ph);
      frame.pushSprite(0, 0);
      lcd.clearClipRect();
    } else {
      lcd.startWrite();
      drawPulse(lcd, now, px, py, pw, ph);
      lcd.endWrite();
    }
  }
}

void wake() {
  lastActive = millis();
  if (!asleep) return;
  asleep = false;
  dirty = true;
  apply();  // the backlight back on
}

bool settingsChanged(Ui& out) {
  if (!ui.settingsChanged) return false;
  ui.settingsChanged = false;
  out = ui;
  return true;
}

void redraw() { dirty = true; }

void showWifi() {
  ui.page = P_MENU;
  ui.view = V_WIFI;
  ui.msg[0] = 0;
  wake();
  dirty = true;
}

}  // namespace screen
