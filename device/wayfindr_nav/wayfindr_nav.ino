#include <Arduino.h>
#include <SPI.h>
#include <TFT_eSPI.h>

// Wayfindr device with real positioning: LCD_TFT_eSPI (screens + phone link) + receiver_WIfi_PDR_nav (WiFi RSSI +
// CMPS12 compass + steps), in one sketch. Those two folders stay as they were.
// ESP32-S3 + ILI9341 2.4" TFT, CMPS12 on I2C (SDA 8, SCL 9), WiFi anchors "ftm_anchor1".."3" on channel 6.
// Needs ArduinoJson v7. Edit the map in pos.h (anchors) and nav.h (checkpoints).
//   The phone sends the trip over BLE (link.h); every checkpoint name must be in nav.h NAV_POINTS.
//   pos.h works out where you are, nav.h turns that into the Navigasi screen. All of them only send events to app.h.
// Until the two side buttons are wired, BOOT and Serial Monitor (115200) stand in for them:
//   BOOT tap (< 0.4 s) = Eksplorasi, BOOT hold = Tolong (ring starts at 0.4 s, full after 2 s more)
//   Serial: e = Eksplorasi, t = Tolong (full 2 s hold), x = cancel help (as if from the phone),
//           g = trip through every NAV_POINTS checkpoint without the phone (real positioning),
//           n = count the current checkpoint as reached,
//           c / v = start / end step-length calibration (walk 3 m between them),
//           r = fake demo trip without positioning (repeats), p = stand still / walk in that demo
// Every screen change and vibration event is printed to Serial.

TFT_eSPI tft = TFT_eSPI();
TFT_eSprite fb = TFT_eSprite(&tft);

#include "app.h"
#include "sim.h"
#include "pos.h"
#include "nav.h"
#include "link.h"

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

// 'g': every map checkpoint in NAV_POINTS order, as if the phone had sent them.
void mapTrip(uint32_t now) {
  static const char *names[NAV_POINT_N];
  for (int i = 0; i < NAV_POINT_N; i++) names[i] = NAV_POINTS[i].name;
  simRelease();
  navTrip(app, names, NAV_POINT_N, now);
}

void readSerial(uint32_t now) {
  static uint32_t fakeHoldEnd = 0;  // 't' holds Tolong for a full 2 s
  if (fakeHoldEnd && now >= fakeHoldEnd) { appHelpHold(app, false, now); fakeHoldEnd = 0; }
  while (Serial.available()) {
    switch (Serial.read()) {
      case 'e': appExplore(app, now); break;
      case 't': appHelpHold(app, true, now); fakeHoldEnd = now + HOLD_MS + 100; break;
      case 'x': appHelpUpdate(app, HELP_CANCELLED, "", "", now); break;
      case 'g': fakeHoldEnd = 0; mapTrip(now); break;
      case 'n': if (navActive()) navSkip(app, now); else simSkip(app, now); break;
      case 'c': posStepCalStart(); break;
      case 'v': posStepCalEnd(); break;
      case 'r': fakeHoldEnd = 0; navStop(); simStart(app, now, true); break;
      case 'p': simToggleStop(app, now); break;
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

// Without PSRAM a 16-bit sprite (~150 KB) + BLE + WiFi left 2 KB free, and the WiFi event task aborted on its next
// allocation. So the radios start first, and a sprite depth is kept only if HEAP_RESERVE is still free after it.
const uint32_t HEAP_RESERVE = 40000;

bool makeSprite(int depth) {
  fb.setColorDepth(depth);
  if (!fb.createSprite(tft.width(), tft.height())) return false;
  if (ESP.getFreeHeap() >= HEAP_RESERVE) return true;
  fb.deleteSprite();
  return false;
}

void setup() {
  Serial.begin(115200);
  Serial.printf("PSRAM %u bytes%s\n", (unsigned)ESP.getPsramSize(), psramFound() ? "" : " (off: Tools > PSRAM, or none on this board)");
  pinMode(BTN_BOOT, INPUT_PULLUP);
  tft.init();
  tft.setRotation(3);  // landscape, 320x240, flipped 180° (1 = the other way up)
  tft.fillScreen(TFT_BLACK);

  linkBegin();
  posBegin();   // after BLE: WiFi and BLE share the radio
  Serial.printf("free heap after BLE + WiFi: %u bytes\n", (unsigned)ESP.getFreeHeap());

  // 16-bit 320x240 needs ~150 KB (in PSRAM if there is any); 8-bit ~75 KB
  if (!makeSprite(16) && !makeSprite(8)) {
    tft.drawString("Not enough RAM for sprite", 10, 10, 2);
    while (true) delay(1000);
  }
  Serial.printf("sprite %dx%d @ %d-bit, free heap %u bytes\n", fb.width(), fb.height(), fb.getColorDepth(),
                (unsigned)ESP.getFreeHeap());
  Serial.println("BOOT: tap = Eksplorasi, hold = Tolong. Keys: e Eksplorasi, t Tolong, x cancel help, g map trip, "
                 "n next checkpoint, c/v step calibration, r fake demo trip, p stand still/walk (demo)");
  simStart(app, millis(), false);
}

void loop() {
  uint32_t now = millis();
  readBoot(now);
  readSerial(now);
  linkPoll(app, now);
  posPoll(now);
  navStep(app, ekf.init, ekf.x, ekf.y, bearing, moving, now);
  simStep(app, now);
  appTick(app, now);
  if (app.dirty || appAnimating(app, now)) {  // redraw only when something shown changed or is moving
    appDraw(app, now);
    pushChanged();
  }
}
