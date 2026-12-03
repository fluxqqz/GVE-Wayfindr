#include <Arduino.h>
#include <SPI.h>
#include <TFT_eSPI.h>

// ESP32-S3 + ILI9341 2.4" TFT (display only, no touch)
// The phone sends the trip over BLE (link.h, needs ArduinoJson v7); walking is still faked (sim.h) until
// positioning exists. Both only send events to the screen rules (app.h).
// Until the two side buttons are wired, BOOT and Serial Monitor (115200) stand in for them:
//   BOOT tap (< 0.4 s) = Eksplorasi, BOOT hold = Tolong (ring starts at 0.4 s, full after 2 s more)
//   Serial: e = Eksplorasi, t = Tolong (full 2 s hold), x = cancel help (as if from the phone),
//           p = stand still / walk, n = skip to the next checkpoint, r = demo trip without the phone (repeats)
// Every screen change and vibration event is printed to Serial.

TFT_eSPI tft = TFT_eSPI();
TFT_eSprite fb = TFT_eSprite(&tft);

#include "app.h"
#include "sim.h"
#include "link.h"

const int BTN_BOOT = 0;           // change to the Eksplorasi/Tolong pins once the buttons are wired
const int LED_TFT_PIN = 6;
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
      case 'r': fakeHoldEnd = 0; simStart(app, now, true); break;
    }
  }
}

// Push only the rows that changed since the last frame. A full-screen push takes ~30 ms and the ILI9341
// (no tearing pin wired) shows it sweeping down the panel, which reads as flicker.
// shortcut: 32-bit row hashes; a collision would leave one row stale until it changes again.
void pushChanged() {
  static uint32_t rowHash[320];  // enough rows for either rotation
  const int w = fb.width(), h = fb.height(), words = w * fb.getColorDepth() / 32;
  const uint32_t *p = (const uint32_t *)fb.getPointer();
  int first = -1;  // start of the current run of changed rows
  for (int y = 0; y <= h; y++) {
    bool changed = false;
    if (y < h) {
      uint32_t hash = 2166136261u;  // FNV-1a over the row's words
      for (int i = 0; i < words; i++) hash = (hash ^ *p++) * 16777619u;
      changed = hash != rowHash[y];
      rowHash[y] = hash;
    }
    if (changed && first < 0) first = y;
    else if (!changed && first >= 0) { fb.pushSprite(0, first, 0, first, w, y - first); first = -1; }
  }
}

void setup() {
  Serial.begin(115200);
  Serial.printf("PSRAM %u bytes%s\n", (unsigned)ESP.getPsramSize(), psramFound() ? "" : " (off: Tools > PSRAM, or none on this board)");
  pinMode(BTN_BOOT, INPUT_PULLUP);
  // pinMode(LED_TFT_PIN, OUTPUT);
  tft.init();
  tft.setRotation(1);  // landscape, 320x240
  tft.fillScreen(TFT_BLACK);
  
  // digitalWrite(LED_TFT_PIN, HIGH);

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
  linkBegin();  // after the sprite, so the screen gets its RAM first
  Serial.printf("free heap after BLE: %u bytes\n", (unsigned)ESP.getFreeHeap());
  Serial.println("BOOT: tap = Eksplorasi, hold = Tolong. Keys: e Eksplorasi, t Tolong, x cancel help, "
                 "p stand still/walk, n next checkpoint, r demo trip");
  simStart(app, millis(), false);
}

void loop() {
  uint32_t now = millis();
  readBoot(now);
  readSerial(now);
  linkPoll(app, now);
  simStep(app, now);
  appTick(app, now);
  if (app.dirty || appAnimating(app, now)) {  // redraw only when something shown changed or is moving
    appDraw(app, now);
    pushChanged();
  }
}
