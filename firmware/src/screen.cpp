#include "screen.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include "frame_diff.h"
#include <mutex>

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
// What the panel shows now, so only what changed is sent (a whole picture takes about 65 ms)
uint16_t* shown = nullptr;
bool shownOk = false;

// timings for the serial console
struct Stats {
  uint32_t draws = 0, drawSum = 0, drawMax = 0, sendSum = 0, sendMax = 0, pxSum = 0, full = 0;
} st;

// Sends the frame: all of it the first time, after that only what differs from what is shown
void send() {
  uint32_t t0 = micros(), px;
  uint16_t* f = (uint16_t*)frame.getBuffer();
  if (!shown || !shownOk || !f) {
    frame.pushSprite(0, 0);
    if (shown && f) memcpy(shown, f, (size_t)W * H * 2), shownOk = true;
    px = (uint32_t)W * H;
    st.full++;
  } else {
    lcd.startWrite();
    px = framediff::changes(f, shown, W, H, [&](int x, int y, int w, int h) {
      lcd.setClipRect(x, y, w, h);
      frame.pushSprite(0, 0);
      memcpy(shown + (size_t)y * W, f + (size_t)y * W, (size_t)h * W * 2);  // whole rows: the rest is equal
    });
    lcd.clearClipRect();
    lcd.endWrite();
  }
  uint32_t ms = (micros() - t0 + 500) / 1000;
  st.sendSum += ms, st.pxSum += px / 100;
  if (ms > st.sendMax) st.sendMax = ms;
}
Ui ui;
bool dirty = true, wasTouched = false, flipped = false;
bool asleep = false;     // the screen saver: backlight off until a touch
uint8_t shownBright = 0;
uint32_t lastDraw = 0, lastTouch = 0, lastPulse = 0;
uint32_t lastActive = 0;  // last touch, or wake()
// A press: shown at once where the finger is (pressedLook), acted on when the finger lifts, at
// the place where it came down. Sliding off the button lets it go.
struct Press {
  bool on = false;
  int x = 0, y = 0, rx = 0, ry = 0, rw = 0, rh = 0;
} prs;
uint32_t seenAt = 0;  // the touch screen last saw the finger

void showPressed() {
  if (!useFrame) return;
  pressedLook((uint16_t*)frame.getBuffer(), W, H, prs.rx, prs.ry, prs.rw, prs.rh);
  send();
}

void apply() {
  if (asleep) return;
  if (ui.bright != shownBright) {
    shownBright = ui.bright;
    lcd.setBrightness((uint16_t)ui.bright * 255 / 100);
  }
  if (ui.flip != flipped) {
    flipped = ui.flip;
    lcd.setRotation(flipped ? 3 : 1);
    shownOk = false;  // the panel's picture is turned: send all of it
  }
}

}  // namespace

void begin(uint8_t bright, bool flip, bool voice, uint8_t volume, uint8_t theme, uint8_t sleepMin,
           uint8_t idleTenths, uint8_t alarmSoc, uint8_t startTenths) {
  ui.alarmSoc = alarmSoc;
  ui.startTenths = startTenths;
  ui.theme = theme < T_COUNT ? theme : T_DAY;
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
  if (useFrame) shown = (uint16_t*)heap_caps_malloc((size_t)W * H * 2, MALLOC_CAP_SPIRAM);
}

void message(const char* line, float progress) {
  if (useFrame) {
    splash(frame, line, ui.theme, progress);
    shownOk = false;
    send();
  } else {
    splash(lcd, line, ui.theme, progress);
  }
}

void service(const scr::Dev* d, int n, Info& in, const Actions& a) {
  int32_t x = 0, y = 0;
  bool t = lcd.getTouch(&x, &y);
  uint32_t now = millis();
  if (t) seenAt = now;
  // a reading or two without the finger is not a lift yet
  bool touching = t || (wasTouched && now - seenAt < 40);
  bool tap = touching && !wasTouched, lift = !touching && wasTouched;
  wasTouched = touching;
  if (t) lastActive = now;
  if (asleep) {
    if (!tap) return;  // dark: nothing to draw
    wake();            // the touch that wakes the screen presses nothing
    prs.on = false;
    lastTouch = now;
    return;
  }
  if (ui.sleepMin && now - lastActive > ui.sleepMin * 60000UL) {
    asleep = true;
    lcd.setBrightness(0);
    shownBright = 0;
    ui.page = P_HOME;  // it wakes on the overview
    ui.view = V_LIST;
    ui.group = 0;
    ui.confirm = 0;  // a question that was up goes: it is not answered in the dark
    ui.swap = -1;
    ui.msg[0] = 0;
    return;
  }
  if (tap) {  // the finger comes down: the button under it shows at once
    prs.on = hit(x, y, prs.rx, prs.ry, prs.rw, prs.rh);
    prs.x = x, prs.y = y;
    if (prs.on) showPressed();
  } else if (prs.on && t &&
             (x < prs.rx - 14 || x >= prs.rx + prs.rw + 14 || y < prs.ry - 14 || y >= prs.ry + prs.rh + 14)) {
    prs.on = false;  // slid off: let go
    dirty = true;
  }
  if (lift && prs.on) {  // the finger lifts: now it acts
    prs.on = false;
    dirty = true;  // and the pressed look goes
    if (now - lastTouch > 60) {
      lastTouch = now;
      bool changed = press(ui, prs.x, prs.y, d, n, in, a);
      apply();
      // An action may have added or removed a device, and then d points to old data. Draw on the
      // next call, when main has made a new list.
      if (changed) return;
    }
  }
  // live values twice a second; the history, the settings and the like once a second
  const bool live = ui.page == P_HOME || ui.page == P_SOLAR ||
                    (ui.page == P_MENU && (ui.view == V_LIST || ui.view == V_DEVICE || ui.view == V_NEAR));
  if (dirty || now - lastDraw >= (live ? 500u : 1000u)) {
    dirty = false;
    lastDraw = lastPulse = now;
    if (useFrame) {
      uint32_t t0 = micros();
      draw(frame, ui, d, n, in, now);
      if (prs.on) pressedLook((uint16_t*)frame.getBuffer(), W, H, prs.rx, prs.ry, prs.rw, prs.rh);  // still held
      uint32_t ms = (micros() - t0 + 500) / 1000;
      st.draws++, st.drawSum += ms;
      if (ms > st.drawMax) st.drawMax = ms;
      send();
    } else {
      lcd.startWrite();
      draw(lcd, ui, d, n, in, now);
      lcd.endWrite();
    }
    return;
  }
  // between the full pictures: only the running dots on the overview's lines, about 16 times a second
  if (pulsing() && now - lastPulse >= 60) {
    lastPulse = now;
    int r[2][4];
    if (useFrame) {
      int k = drawPulse(frame, now, r);
      uint16_t* f = (uint16_t*)frame.getBuffer();
      for (int i = 0; i < k; i++) {
        lcd.setClipRect(r[i][0], r[i][1], r[i][2], r[i][3]);
        frame.pushSprite(0, 0);
        lcd.clearClipRect();
        if (shown && f && r[i][1] >= 0 && r[i][1] + r[i][3] <= H)  // the panel shows these rows of the frame now
          memcpy(shown + (size_t)r[i][1] * W, f + (size_t)r[i][1] * W, (size_t)r[i][3] * W * 2);
      }
    } else {
      lcd.startWrite();
      drawPulse(lcd, now, r);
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

// ------------------------------------------------------------ update ----

namespace {
struct Upd {
  std::mutex m;
  char line[96] = "";
  float progress = -1;
  uint32_t gen = 0;  // a new line
  bool install = false;
  volatile bool run = false, stopped = true;
} upd;

void updTask(void*) {
  uint32_t drawn = UINT32_MAX;
  while (upd.run) {
    char line[96];
    float p;
    uint32_t gen;
    {
      std::lock_guard<std::mutex> g(upd.m);
      memcpy(line, upd.line, sizeof(line));
      p = upd.progress, gen = upd.gen;
    }
    uint32_t now = millis();
    const char* title = scr::tr(upd.install ? "Installing update" : "Checking for update");
    const char* note = upd.install ? scr::tr("Do not switch off.") : "";
    if (!useFrame) {  // no PSRAM: straight on the panel
      lcd.startWrite();
      if (gen != drawn) updateScreen(lcd, ui.theme, title, line, note, p, now), drawn = gen;
      else {
        int r[2][4];
        updateAnim(lcd, p, now, r);
      }
      lcd.endWrite();
    } else if (gen != drawn) {
      updateScreen(frame, ui.theme, title, line, note, p, now);
      send();
      drawn = gen;
    } else {
      int r[2][4];
      updateAnim(frame, p, now, r);
      uint16_t* f = (uint16_t*)frame.getBuffer();
      lcd.startWrite();
      for (auto& q : r) {
        lcd.setClipRect(q[0], q[1], q[2], q[3]);
        frame.pushSprite(0, 0);
        if (shown && f) memcpy(shown + (size_t)q[1] * W, f + (size_t)q[1] * W, (size_t)q[3] * W * 2);
      }
      lcd.clearClipRect();
      lcd.endWrite();
    }
    vTaskDelay(pdMS_TO_TICKS(40));
  }
  upd.stopped = true;
  vTaskDelete(nullptr);
}
}  // namespace

void updateBegin(bool install) {
  if (upd.run) return;
  {
    std::lock_guard<std::mutex> g(upd.m);
    upd.install = install;
    snprintf(upd.line, sizeof(upd.line), "%s", scr::tr("Connecting to the WiFi …"));
    upd.progress = -1;
    upd.gen++;
  }
  upd.run = true, upd.stopped = false;
  // core 0, beside WiFi: the update itself goes on in setup() on core 1
  if (xTaskCreatePinnedToCore(updTask, "updscreen", 10240, nullptr, 1, nullptr, 0) != pdPASS)
    upd.run = false, upd.stopped = true;
}

void updateStep(const char* line, float progress) {
  std::lock_guard<std::mutex> g(upd.m);
  if (strcmp(upd.line, line)) {
    snprintf(upd.line, sizeof(upd.line), "%s", line);
    upd.gen++;
  }
  upd.progress = progress;
}

void updateEnd() {
  if (!upd.run) return;
  upd.run = false;
  for (int i = 0; i < 50 && !upd.stopped; i++) delay(10);
  dirty = true;
}

void stats(char* out, size_t n, bool reset) {
  uint32_t k = st.draws ? st.draws : 1;
  snprintf(out, n, "screen: %u pictures, draw %u ms (max %u), send %u ms (max %u), %u%% sent, %u full",
           (unsigned)st.draws, (unsigned)(st.drawSum / k), (unsigned)st.drawMax, (unsigned)(st.sendSum / k),
           (unsigned)st.sendMax, (unsigned)(st.pxSum / k * 100 / (W * H / 100)), (unsigned)st.full);
  if (reset) st = Stats();
}

void devicesChanged() {
  if (ui.view == V_DEVICE) ui.view = V_LIST;
  if (ui.swap >= 0 && (ui.view == V_NEAR || ui.view == V_KEY)) ui.view = V_LIST;
  ui.swap = -1;
  ui.armed = false;
  dirty = true;
}

void showWifi() {
  ui.page = P_MENU;
  ui.view = V_WIFI;
  ui.group = 0;
  ui.msg[0] = 0;
  wake();
  dirty = true;
}

}  // namespace screen
