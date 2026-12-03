// Positioning, moved over from receiver_WIfi_PDR_nav.ino (that sketch stays as the anchor-tuning tool).
//   WiFi: beacon RSSI of the anchors ("ftm_anchor1".."3" on POS_WIFI_CHANNEL), median over 2 s -> EMA
//         -> distance 10^((rssi1m - RSSI)/(10 n)) -> horizontal distance -> weighted centroid + trilateration
//   CMPS12 compass (I2C): absolute heading (0 = north, clockwise), and steps from |a|
//   2-state EKF [x, y]: each step moves the estimate stepLen along the heading, each WiFi fix corrects it.
// Map +Y points at compass bearing MAP_Y_BEARING, map +X at MAP_Y_BEARING + 90. Metres throughout.
// Define POS_NO_HW to build only the math (PC tests): no WiFi, I2C or NVS.
#pragma once
#include <math.h>
#include <stdint.h>
#ifndef APP_LOG
#define APP_LOG(...) Serial.printf(__VA_ARGS__)
#endif

// ---------------- map: EDIT anchor SSIDs, positions (m), path-loss n, height (m), RSSI at 1 m ----------------
// rssi1m = RSSI at 1 m of straight-line distance (see the receiver sketch for how it was corrected for height).
struct AnchorDef { uint8_t id; const char *ssid; float x, y; float n; float z; int8_t rssi1m; };
const AnchorDef MAP_ANCHORS[] = {
  {1, "ftm_anchor1", 0.0f, 0.0f, 2.7f, 1.55f, -27},
  {2, "ftm_anchor2", 0.0f, 5.6f, 2.7f, 1.55f, -26},
  {3, "ftm_anchor3", 3.0f, 3.8f, 2.7f, 1.55f, -26},
};
const int MAP_N = sizeof(MAP_ANCHORS) / sizeof(MAP_ANCHORS[0]);
const float MAP_Y_BEARING = 100.0f;  // compass bearing of map +Y

// ---------------- tuning (same values as the receiver sketch) ----------------
#define POS_WIFI_CHANNEL 6           // must match the anchors
const uint32_t POS_SCAN_MS = 200;    // passive dwell on the channel; beacons come every 102.4 ms
const bool POS_USE_HEIGHT = true;
const float POS_RX_Z = 1.4f;         // receiver height, m
const float POS_D_MIN = 0.3f, POS_D_MAX = 30.0f;
const int POS_WIN = 32;              // RSSI ring slots per anchor
const uint32_t POS_RSSI_WIN_MS = 2000, POS_STALE_MS = 2000, POS_FIX_MS = 250;
const int POS_RSSI_MIN_N = 2;        // fewer fresh samples than this -> anchor ignored
const float POS_EMA_ALPHA = 0.35f;
const int POS_MIN_BEACONS = 3, POS_TOP_N = 4, POS_GN_ITERS = 12;
const float POS_ROBUST_SIGMA = 0.8f, POS_W_EXP = 2.0f;
#define POS_SOURCE_CENTROID 1        // 1 = the weighted centroid feeds the EKF, 0 = trilateration

const float EKF_R_MIN = 1.0f, EKF_R_MAX = 9.0f;  // m^2, measurement variance floor and cap
const float EKF_GATE_CHI2 = 9.21f;   // 99 %, 2 dof
const uint8_t EKF_REJ_RESET = 3;     // consecutive rejects -> re-seed onto the fix ...
const float EKF_AGREE_M = 2.5f;      // ... if the last two fixes agree this closely

const float STEP_LEN_M = 0.50f, STEP_CAL_M = 3.0f, STEP_LEN_SIGMA = 0.12f;
const float HEADING_SIGMA_DEG = 10.0f, PDR_HEADING_OFFSET = 0.0f, PDR_Q_STEP = 0.03f;
#define PDR_REQUIRE_CALIB 0          // 1 = no step moves the position until the magnetometer is calibrated
const float STEP_LOW_G = 0.03f, STEP_HIGH_G = 0.08f;
const uint8_t STEP_CONFIRM = 2;      // steps in a row before PDR moves the position
const uint32_t STEP_MIN_MS = 320, STEP_TIMEOUT_MS = 1200;
const float ACC_BASELINE_A = 0.01f;  // per 10 ms sample: ~1 s |a| baseline

#define POS_DEBUG 1                  // one "pos:" line per second on Serial
const float POS_DEG = 0.017453293f;  // degrees -> radians

// ---------------- state ----------------
struct EKF2 { float x, y, p00, p01, p11; bool init; };
EKF2 ekf = {0, 0, 1, 0, 1, false};
float bearing = 0;            // compass, 0..360, 0 = north, clockwise
bool moving = false;          // a step within STEP_TIMEOUT_MS
uint8_t calib = 0;            // CMPS12 calibration byte, 0xFF = all calibrated
uint32_t stepCount = 0;
float stepLen = STEP_LEN_M;   // replaced by the stored calibration at boot

static uint32_t lastStepMs = 0;
static bool stepArmed = false, accSlowInit = false;
static float accSlow = 1.0f;
static uint8_t stepRun = 0;
static uint8_t rejStreak = 0;
static float fixX[2], fixY[2];
static uint8_t fixN = 0;

// ---------------- RSSI -> distance -> position ----------------
struct PosSamp { int8_t rssi; uint32_t ms; };
struct PosAnchor { PosSamp buf[POS_WIN]; uint8_t head, count; uint32_t lastMs; float ema; bool seen, emaInit; };
static PosAnchor posAnchors[MAP_N];
struct Cand { float rssi, x, y, d; };

// Median of the samples newer than POS_RSSI_WIN_MS (the ring is time-ordered: newest first, stop at the first old one).
static int medianRecent(const PosAnchor &b, uint32_t now, uint8_t &used) {
  int8_t t[POS_WIN];
  used = 0;
  for (uint8_t i = 0; i < b.count; i++) {
    uint8_t k = (uint8_t)((b.head + POS_WIN - 1 - i) % POS_WIN);
    if (now - b.buf[k].ms > POS_RSSI_WIN_MS) break;
    t[used++] = b.buf[k].rssi;
  }
  for (uint8_t i = 1; i < used; i++) {
    int8_t k = t[i]; int j = i - 1;
    while (j >= 0 && t[j] > k) { t[j + 1] = t[j]; j--; }
    t[j + 1] = k;
  }
  return used ? t[used / 2] : 0;
}

void posAddSample(int a, int rssi, uint32_t now) {
  PosAnchor &an = posAnchors[a];
  an.buf[an.head] = {(int8_t)rssi, now};
  an.head = (an.head + 1) % POS_WIN;
  if (an.count < POS_WIN) an.count++;
  an.lastMs = now;
  an.seen = true;
}

float rssiToDistance(float rssi, int rssi1m, float n) {
  float d = powf(10.0f, ((float)rssi1m - rssi) / (10.0f * n));
  return fminf(fmaxf(d, POS_D_MIN), POS_D_MAX);
}

float horizontalDistance(float d3, float anchorZ) {
  if (!POS_USE_HEIGHT) return d3;
  float dz = anchorZ - POS_RX_Z, h2 = d3 * d3 - dz * dz;
  return h2 > POS_D_MIN * POS_D_MIN ? sqrtf(h2) : POS_D_MIN;
}

// c[] sorted strongest first.
void centroid(const Cand *c, int n, float &x, float &y) {
  float best = c[0].rssi, sw = 0, sx = 0, sy = 0;
  for (int i = 0; i < n; i++) {
    float w = powf(10.0f, (c[i].rssi - best) / (10.0f * POS_W_EXP));
    sw += w; sx += w * c[i].x; sy += w * c[i].y;
  }
  x = sx / sw; y = sy / sw;
}

// Gauss-Newton from the start point in x,y. Weights 1/d^2; Cauchy down-weighting only with 4+ anchors (with 3,
// dropping one lets the solve slide along the other two circles). rms is for the point actually returned.
bool trilaterate(const Cand *c, int n, float &x, float &y, float &rms) {
  float x0 = x, y0 = y;
  bool ok = true;
  for (int it = 0; it < POS_GN_ITERS; it++) {
    float a11 = 0, a12 = 0, a22 = 0, g1 = 0, g2 = 0;
    for (int i = 0; i < n; i++) {
      float dx = x - c[i].x, dy = y - c[i].y, r = fmaxf(sqrtf(dx * dx + dy * dy), 0.05f);
      float res = r - c[i].d, jx = dx / r, jy = dy / r;
      float w = 1.0f / (c[i].d * c[i].d + 0.25f);
      // shortcut: fixed sigma, upgrade to per-range sigma if calibration improves.
      if (it >= 3 && n >= 4) { float u = res / POS_ROBUST_SIGMA; w /= (1.0f + u * u); }
      a11 += w * jx * jx; a12 += w * jx * jy; a22 += w * jy * jy;
      g1 += w * jx * res; g2 += w * jy * res;
    }
    float det = a11 * a22 - a12 * a12;
    if (fabsf(det) < 1e-4f) { ok = false; break; }
    float sx = (-a22 * g1 + a12 * g2) / det, sy = (a12 * g1 - a11 * g2) / det, s2 = sx * sx + sy * sy;
    if (s2 > 4.0f) { float f = 2.0f / sqrtf(s2); sx *= f; sy *= f; s2 = 4.0f; }
    x += sx; y += sy;
    if (s2 < 1e-4f) break;
  }
  if (!ok) { x = x0; y = y0; }
  float s = 0;
  for (int i = 0; i < n; i++) {
    float e = hypotf(x - c[i].x, y - c[i].y) - c[i].d;
    s += e * e;
  }
  rms = sqrtf(s / n);
  return ok;
}

// ---------------- EKF ----------------
void ekfInit(float zx, float zy, float r) { ekf = {zx, zy, r, 0, r, true}; }

static void pushFix(float zx, float zy) {
  fixX[1] = fixX[0]; fixY[1] = fixY[0];
  fixX[0] = zx; fixY[0] = zy;
  if (fixN < 2) fixN++;
}

// WiFi fix -> measurement update. Returns false if the fix was rejected.
bool ekfUpdate(float zx, float zy, float r) {
  pushFix(zx, zy);
  if (!ekf.init) { ekfInit(zx, zy, r); rejStreak = 0; return true; }
  float ex = zx - ekf.x, ey = zy - ekf.y;
  float s00 = ekf.p00 + r, s01 = ekf.p01, s11 = ekf.p11 + r, det = s00 * s11 - s01 * s01;
  if (det < 1e-6f) return false;
  float inv = 1.0f / det;
  float d2 = (ex * (s11 * ex - s01 * ey) + ey * (s00 * ey - s01 * ex)) * inv;  // Mahalanobis distance^2
  if (d2 > EKF_GATE_CHI2) {
    // A gate that only rejects never recovers after false steps: re-seed, but only when the last two fixes
    // agree, so one wild jump cannot yank the position.
    bool agree = fixN >= 2 && hypotf(fixX[0] - fixX[1], fixY[0] - fixY[1]) < EKF_AGREE_M;
    if (++rejStreak >= EKF_REJ_RESET && agree) {
      ekfInit(zx, zy, r);
      rejStreak = 0;
      APP_LOG("pos: EKF re-seeded on the WiFi fix (d2 %.1f)\n", d2);
      return true;
    }
    return false;
  }
  rejStreak = 0;
  float k00 = (ekf.p00 * s11 - ekf.p01 * s01) * inv, k01 = (ekf.p01 * s00 - ekf.p00 * s01) * inv;
  float k10 = (ekf.p01 * s11 - ekf.p11 * s01) * inv, k11 = (ekf.p11 * s00 - ekf.p01 * s01) * inv;
  ekf.x += k00 * ex + k01 * ey;
  ekf.y += k10 * ex + k11 * ey;
  float p00 = (1 - k00) * ekf.p00 - k01 * ekf.p01, p01 = (1 - k00) * ekf.p01 - k01 * ekf.p11;
  float p11 = -k10 * ekf.p01 + (1 - k11) * ekf.p11;
  ekf.p00 = fmaxf(p00, 1e-4f); ekf.p11 = fmaxf(p11, 1e-4f);
  float lim = sqrtf(ekf.p00 * ekf.p11);  // keep P positive definite, or later fixes are silently refused
  ekf.p01 = fminf(fmaxf(p01, -lim), lim);
  return true;
}

// Math heading: 0 = map +X, counter-clockwise (the compass is 0 = north, clockwise).
float headingDeg() {
  float h = (MAP_Y_BEARING + 90.0f) - bearing;
  while (h > 180.0f) h -= 360.0f;
  while (h < -180.0f) h += 360.0f;
  return h;
}

// One step along the heading; heading error grows the sideways variance, step-length error the along one.
void pdrStep() {
  if (!ekf.init) return;
  if (PDR_REQUIRE_CALIB && (calib & 0x03) != 3) return;
  float h = (headingDeg() + PDR_HEADING_OFFSET) * POS_DEG, c = cosf(h), s = sinf(h);
  ekf.x += stepLen * c;
  ekf.y += stepLen * s;
  float along = STEP_LEN_SIGMA * STEP_LEN_SIGMA, side = stepLen * HEADING_SIGMA_DEG * POS_DEG;
  side *= side;
  ekf.p00 += along * c * c + side * s * s + PDR_Q_STEP;
  ekf.p01 += (along - side) * c * s;
  ekf.p11 += along * s * s + side * c * c + PDR_Q_STEP;
}

// Step detector on |a| (g), one call per 10 ms sample: a trough arms it, the next peak fires one step.
// Returns true when a step was counted.
bool stepFeed(float aMag, uint32_t t) {
  if (!accSlowInit) { accSlow = aMag; accSlowInit = true; }
  accSlow += ACC_BASELINE_A * (aMag - accSlow);
  float bounce = aMag - accSlow;
  bool step = false;
  if (bounce < -STEP_LOW_G) stepArmed = true;
  if (stepArmed && bounce > STEP_HIGH_G && t - lastStepMs >= STEP_MIN_MS) {
    stepArmed = false;
    lastStepMs = t;
    stepCount++;
    step = true;
    if (stepRun < 255) stepRun++;
    if (stepRun >= STEP_CONFIRM) pdrStep();  // one shake alone moves nothing
  }
  moving = stepCount && t - lastStepMs < STEP_TIMEOUT_MS;
  if (!moving) stepRun = 0;
  return step;
}

// Every POS_FIX_MS: anchors heard recently -> WiFi fix -> EKF. Returns false if too few anchors.
bool posFix(uint32_t now) {
  Cand cand[MAP_N];
  int nc = 0;
  for (int i = 0; i < MAP_N; i++) {
    PosAnchor &b = posAnchors[i];
    if (!b.seen) continue;
    if (now - b.lastMs > POS_STALE_MS) { b.count = b.head = 0; b.emaInit = false; continue; }
    uint8_t used;
    int med = medianRecent(b, now, used);
    if (used < POS_RSSI_MIN_N) continue;
    b.ema = b.emaInit ? POS_EMA_ALPHA * med + (1 - POS_EMA_ALPHA) * b.ema : (float)med;
    b.emaInit = true;
    const AnchorDef &d = MAP_ANCHORS[i];
    cand[nc++] = {b.ema, d.x, d.y, horizontalDistance(rssiToDistance(b.ema, d.rssi1m, d.n), d.z)};
  }
  for (int i = 1; i < nc; i++) {  // strongest first
    Cand k = cand[i]; int j = i - 1;
    while (j >= 0 && cand[j].rssi < k.rssi) { cand[j + 1] = cand[j]; j--; }
    cand[j + 1] = k;
  }
  int use = nc < POS_TOP_N ? nc : POS_TOP_N;
  if (use < POS_MIN_BEACONS) return false;
  float cx, cy, rms;
  centroid(cand, use, cx, cy);
  float tx = cx, ty = cy;
  if (!trilaterate(cand, use, tx, ty, rms)) { tx = cx; ty = cy; }
  // shortcut: the variance comes from the trilateration fit even when the centroid is the fix.
  float var = fminf(fmaxf(rms * rms, EKF_R_MIN), EKF_R_MAX);
  if (POS_SOURCE_CENTROID) ekfUpdate(cx, cy, var);
  else ekfUpdate(tx, ty, var);
  return true;
}

#ifndef POS_NO_HW
#include <WiFi.h>
#include <Wire.h>
#include <Preferences.h>

const int POS_I2C_SDA = 8, POS_I2C_SCL = 9;  // CMPS12 pins 2 and 3 (TFT uses 5/7/15/16/17/18)
const uint8_t CMPS12_ADDR = 0x60;
const int CMPS12_LEN = 31;                     // registers 0x00..0x1E in one burst
const uint32_t COMPASS_PERIOD_MS = 10;         // 100 Hz
#define FLIP_MODE 1                            // 0 upright, 1 side-axis flip, 2 upside down (+180)
const float ACC_LSB_PER_MS2 = 100.0f;          // 100 LSB = 1 m/s^2

bool compassOk = false;
static bool scanBusy = false, calibSaved = false;
static uint8_t calibPrinted = 0xFF;
static uint32_t lastCompassMs = 0, lastFixMs = 0, lastPosLogMs = 0, calBaseSteps = 0;
static bool stepCalBusy = false;
static Preferences posPrefs;

static void startScan() {
  // async, no hidden, passive, dwell, channel
  scanBusy = WiFi.scanNetworks(true, false, true, POS_SCAN_MS, POS_WIFI_CHANNEL) == WIFI_SCAN_RUNNING;
}

// Finished scan -> one sample per anchor, then the next scan.
static void pollScan(uint32_t now) {
  if (!scanBusy) { startScan(); return; }
  int16_t n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return;
  bool hit[MAP_N] = {false};
  for (int i = 0; i < n; i++) {
    String ssid = WiFi.SSID(i);
    for (int a = 0; a < MAP_N; a++)
      if (!hit[a] && ssid == MAP_ANCHORS[a].ssid) { posAddSample(a, WiFi.RSSI(i), now); hit[a] = true; }
  }
  WiFi.scanDelete();
  startScan();
}

static bool readCompass(float &outBearing, int16_t acc[3], uint8_t &outCalib) {
  uint8_t buf[CMPS12_LEN];
  Wire.beginTransmission(CMPS12_ADDR);
  Wire.write(0x00);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(CMPS12_ADDR, (uint8_t)CMPS12_LEN) != CMPS12_LEN) return false;
  for (int i = 0; i < CMPS12_LEN; i++) buf[i] = Wire.read();
  outBearing = ((buf[2] << 8) | buf[3]) / 10.0f;
  for (int i = 0; i < 3; i++) acc[i] = (int16_t)((buf[12 + i * 2] << 8) | buf[13 + i * 2]);
  outCalib = buf[30];
#if FLIP_MODE == 2
  outBearing += 180.0f;  // upside down: the arrow points backward (axis flips do not change |a|)
  if (outBearing >= 360.0f) outBearing -= 360.0f;
#endif
  return true;
}

static void printCalib(uint8_t cal) {
  APP_LOG("CMPS12: calibration %d,%d,%d,%d (sys,gyro,acc,mag) -> %s\n", (cal >> 6) & 3, (cal >> 4) & 3,
          (cal >> 2) & 3, cal & 3, cal == 0xFF ? "CALIBRATED" : "NOT CALIBRATED");
}

// Store the calibration profile in the CMPS12 EEPROM (0xF0, 0xF5, 0xF6, 20 ms apart); it reloads after a reset.
static void saveCalib() {
  for (uint8_t cmd : {0xF0, 0xF5, 0xF6}) {
    Wire.beginTransmission(CMPS12_ADDR);
    Wire.write(0x00);
    Wire.write(cmd);
    Wire.endTransmission();
    delay(20);
  }
  APP_LOG("CMPS12: calibration profile stored in EEPROM\n");
}

static void compassPoll(uint32_t t) {
  if (!compassOk || t - lastCompassMs < COMPASS_PERIOD_MS) return;
  lastCompassMs = t;
  int16_t acc[3];
  uint8_t cal;
  if (!readCompass(bearing, acc, cal)) { moving = false; stepRun = 0; return; }  // dead bus: keep the position
  if (cal == 0xFF && !calibSaved) { calibSaved = true; saveCalib(); }
  if (cal != calibPrinted) { calibPrinted = cal; printCalib(cal); }
  calib = cal;
  const float toG = 1.0f / (ACC_LSB_PER_MS2 * 9.80665f);
  stepFeed(sqrtf((float)acc[0] * acc[0] + (float)acc[1] * acc[1] + (float)acc[2] * acc[2]) * toG, t);
}

// After BLE (linkBegin): WiFi and BLE share the radio, the ESP32 core time-slices them.
void posBegin() {
  posPrefs.begin("pdr", false);
  stepLen = posPrefs.getFloat("step", STEP_LEN_M);
  Wire.begin(POS_I2C_SDA, POS_I2C_SCL);
  Wire.setClock(100000);  // the CMPS12 clock-stretches; 400 kHz is risky
  Wire.setTimeOut(50);
  float b; int16_t acc[3]; uint8_t cal;
  compassOk = readCompass(b, acc, cal);
  if (compassOk) { calibPrinted = cal; printCalib(cal); }
  APP_LOG(compassOk ? "CMPS12: ok, heading + steps\n" : "CMPS12: not found, no heading and no steps\n");
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  startScan();
  APP_LOG("pos: %d anchors on channel %d, step %.2f m (c = start step calibration, v = end after %.0f m)\n", MAP_N,
          POS_WIFI_CHANNEL, stepLen, STEP_CAL_M);
}

// Call every loop().
void posPoll(uint32_t now) {
  pollScan(now);
  compassPoll(now);
  if (now - lastFixMs < POS_FIX_MS) return;
  lastFixMs = now;
  posFix(now);
#if POS_DEBUG
  if (now - lastPosLogMs >= 1000) {
    lastPosLogMs = now;
    if (ekf.init) APP_LOG("pos: (%.2f, %.2f) sigma %.2f m, compass %.0f, steps %lu%s", ekf.x, ekf.y,
                          sqrtf(ekf.p00 + ekf.p11), bearing, (unsigned long)stepCount, moving ? ", walking" : "");
    else APP_LOG("pos: no fix yet (need %d anchors)", POS_MIN_BEACONS);
    // internal RAM now / lowest so far, and PSRAM: a falling "now" is a leak, a low flat one is just too little RAM
    APP_LOG(" | heap %u (min %u), psram %u\n", (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap(),
            (unsigned)ESP.getFreePsram());
  }
#endif
}

// Step-length calibration: start, walk STEP_CAL_M metres normally, end. Stored in NVS.
void posStepCalStart() {
  calBaseSteps = stepCount;
  stepCalBusy = true;
  APP_LOG("STEP CAL: walk %.1f m now, then send 'v'\n", STEP_CAL_M);
}

void posStepCalEnd() {
  if (!stepCalBusy) { APP_LOG("STEP CAL: send 'c' first\n"); return; }
  stepCalBusy = false;
  uint32_t n = stepCount - calBaseSteps;
  if (!n) { APP_LOG("STEP CAL: 0 steps, nothing changed\n"); return; }
  stepLen = STEP_CAL_M / n;
  posPrefs.putFloat("step", stepLen);
  APP_LOG("STEP CAL: %lu steps in %.1f m -> %.3f m per step (stored)\n", (unsigned long)n, STEP_CAL_M, stepLen);
}
#endif
