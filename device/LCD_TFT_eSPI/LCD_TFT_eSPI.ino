#include <Arduino.h>
#include <SPI.h>
#include <TFT_eSPI.h>

// ESP32-S3 + ILI9341 2.4" TFT (display only, no touch)
// Dummy trip: a fake 5-checkpoint trip (sim.h) drives the real screen rules (app.h).
// Until the two side buttons are wired, BOOT and Serial Monitor (115200) stand in for them:
//   BOOT tap (< 0.4 s) = Eksplorasi, BOOT hold = Tolong (ring starts at 0.4 s, full after 2 s more)
//   Serial: e = Eksplorasi, t = Tolong (full 2 s hold), x = cancel help (as if from the phone),
//           p = stand still / walk, n = skip to the next checkpoint, r = restart the trip
// Every screen change and vibration event is printed to Serial.

TFT_eSPI tft = TFT_eSPI();
TFT_eSprite fb = TFT_eSprite(&tft);

#include "app.h"
#include "sim.h"

const int BTN_BOOT = 0;           // change to the Eksplorasi/Tolong pins once the buttons are wired
const uint32_t TAP_MS = 400, DEBOUNCE_MS = 20;

App app;

void readBoot(uint32_t now) {
  static bool pressed = false, holding = false;
  static uint32_t changedAt = 0, pressedAt = 0;
  bool down = digitalRead(BTN_BOOT) == LOW;
  if (down != pressed && now - changedAt >= DEBOUNCE_MS) {
    pressed = down;
    changedAt = now;
    if (down) { pressedAt = now; holding = false; }
    else if (holding) appHelpHold(app, false, now);
    else appExplore(app, now);
  }
  if (pressed && !holding && now - pressedAt >= TAP_MS) {
    holding = true;
    appHelpHold(app, true, now);
  }
}

void readSerial(uint32_t now) {
  static uint32_t fakeHoldEnd = 0;  // 't' holds Tolong for a full 2 s
  if (fakeHoldEnd && now >= fakeHoldEnd) { appHelpHold(app, false, now); fakeHoldEnd = 0; }
  while (Serial.available()) {
    switch (Serial.read()) {
      case 'e': appExplore(app, now); break;
      case 't': appHelpHold(app, true, now); fakeHoldEnd = now + HOLD_MS + 100; break;
      case 'x': appHelpUpdate(app, HELP_CANCELLED, "", "", now); break;
      case 'p': simToggleStop(app, now); break;
      case 'n': simSkip(app, now); break;
      case 'r': fakeHoldEnd = 0; simStart(app, now); break;
    }
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(BTN_BOOT, INPUT_PULLUP);
  tft.init();
  tft.setRotation(1);  // landscape, 320x240
  tft.fillScreen(TFT_BLACK);

  // 16-bit 320x240 needs ~150 KB; fall back to 8-bit (~75 KB) if RAM is short (no PSRAM)
  fb.setColorDepth(16);
  if (!fb.createSprite(tft.width(), tft.height())) {
    fb.setColorDepth(8);
    if (!fb.createSprite(tft.width(), tft.height())) {
      tft.drawString("Not enough RAM for sprite", 10, 10, 2);
      while (true) delay(1000);
    }
  }
  Serial.printf("sprite %dx%d @ %d-bit\n", fb.width(), fb.height(), fb.getColorDepth());
  Serial.println("BOOT: tap = Eksplorasi, hold = Tolong. Keys: e Eksplorasi, t Tolong, x cancel help, "
                 "p stand still/walk, n next checkpoint, r restart");
  simStart(app, millis());
}

void loop() {
  uint32_t now = millis();
  readBoot(now);
  readSerial(now);
  simStep(app, now);
  appTick(app, now);
  if (app.dirty || appAnimating(app, now)) {  // redraw only when something shown changed or is moving
    appDraw(app, now);
    fb.pushSprite(0, 0);
  }
}
