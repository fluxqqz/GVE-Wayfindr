// ============================================================
//  WiFi NAV + PDR - WAYPOINT GUIDANCE  (ESP32-S3)
//  Works with FTM/ftm_responder/ftm_responder.ino: softAPs "ftm_anchor1"..
//  "ftm_anchor3" on WIFI_CHANNEL. It does not connect to them; it scans that
//  one channel and reads their beacon RSSI.
//
//  Position pipeline:
//    RSSI -> median over the last RSSI_WIN_MS -> EMA
//    -> distance d_i = 10^((rssi1m_i - RSSI)/(10*n_i))
//    -> horizontal distance  sqrt(d_i^2 - dz_i^2)
//    -> weighted centroid AND least-squares trilateration
//    -> 2-state EKF: steps move the estimate, WiFi fixes correct it
//
//  POS_SOURCE_CENTROID 1 feeds the weighted centroid (the $POS CEN fields)
//  into the EKF; 0 feeds the trilateration point.
//
//  WAYPOINT NAVIGATION: WAYPOINTS[] is a list of map points walked in order.
//  The bearing from the fused EKF position to the next point is compared with
//  the compass bearing, and the serial output says GO STRAIGHT / TURN LEFT /
//  TURN RIGHT / TURN AROUND. Arrival is a radius around the point. 'r' on the
//  serial line restarts the route; the targets are plain x,y, not anchors.
//
//  The CMPS12 compass does two jobs:
//    - absolute heading (North = 0 deg, clockwise) for the arrow and for PDR
//    - step detection from |a|, orientation independent, sampled at 100 Hz
//  Each step adds STEP_LEN_M along the heading; heading error shows up as a
//  sideways variance. Between WiFi fixes the position keeps moving on steps.
//  Map +Y points at MAP_Y_BEARING, so map +X is that plus 90.
//
//  MACHINE OUTPUT (SEND_PYTHON 1), one line each, all start with '$':
//    $MAP,id,x,y
//    $WP,idx,name,x,y,arrive
//    $CFG,mapYBearing
//    $BCN,id,rssi,dist
//    $POS,ms,x,y,rawX,rawY,cenX,cenY,rms,n,nearId   (x,y = fused position)
//    $CEN,ms,x,y                                   (raw weighted centroid, unfiltered)
//    $NOPOS,n
//    $FUS,ms,x,y,headingDeg,steps,sigma   (heading: 0 = +X, CCW; sigma = 1 sigma)
//    $NAV,ms,heading,bearing,err,leg,total,dist,state,msg  (compass deg, + = right)
//    $EVT,text
//    $DBG,ms,moving,devPeak,|a|,bearing,calib   (compass state + calibration bits)
//    $CAL,ms,calib,sys,gyro,acc,mag              (each 0..3, 3 = calibrated)
//    $EKF,ms,ex,ey,d2,accepted,rejStreak,sigma   (WiFi correction, 2 Hz)
//
//  STEP LENGTH: send 'c' over serial, walk STEP_CAL_M (3 m) normally, send 'e'.
//  The result is stored in NVS and reloaded at boot.
// ============================================================
#include <WiFi.h>
#include <Wire.h>
#include <Preferences.h>
#include <math.h>

// ---------------- 1. EDIT THIS: anchor SSIDs, positions (m), N, rssi1m ----------------
// rssi1m = RSSI at 1 m of STRAIGHT-LINE distance. Measured at 1 m horizontally
// with the tag at 1.4 m, so each was corrected by +10*n*log10(sqr(1+(z-1.4)^2))
// (n = 2.7): -32 -> -30 at dz 0.7 m, -31 -> -28 at dz 0.9 m. Re-measure and
// re-correct if the anchors move.
struct AnchorDef { uint8_t id; const char *ssid; float x, y; float n; float z; int8_t rssi1m; };
const AnchorDef MAP_ANCHORS[] = {
  {1, "ftm_anchor1", 0.0f, 0.0f, 2.7f, 1.55f, -27},
  {2, "ftm_anchor2", 0.0f, 5.6f, 2.7f, 1.55f, -26},
  {3, "ftm_anchor3", 3.0f, 3.8f, 2.7f, 1.55f, -26},
};
const int MAP_N = sizeof(MAP_ANCHORS) / sizeof(MAP_ANCHORS[0]);

// ---------------- 1b. EDIT THIS: route waypoints (map metres), walked in order ----------------
// Each point has its own arrival radius: loose for a "via" point you only pass,
// tight for the destination. The name is printed and sent to the viewer, so do
// not put a comma in it.
struct Waypoint { const char* name; float x, y; float arrive; };
const Waypoint WAYPOINTS[] = {
  {"Check In", 0.5f, 1.5f, 1.5f},   // via point, loose radius
  {"Luggage", 0.5f, 5.0f, 1.5f},   // via point
  {"Gate1",  2.5f, 4.0f, 0.8f},   // destination, tighter
};
const int WP_N = sizeof(WAYPOINTS) / sizeof(WAYPOINTS[0]);

#define CLAMP_TO_ROOM 0
#define ROOM_MIN_X    -5.0f
#define ROOM_MAX_X    9.5f
#define ROOM_MIN_Y    0.0f
#define ROOM_MAX_Y    7.5f

// ---------------- 2. Tuning ----------------
#define WIFI_CHANNEL  6          // must match the anchors
#define SCAN_MS       200        // passive dwell per channel; beacons are every 102.4 ms
#define SCAN_PASSIVE  1          // listen only, like the BLE passive scan

#define USE_HEIGHT   1
#define RECEIVER_Z   1.4f
#define D_MIN        0.3f
#define D_MAX        30.0f

// RSSI filter: median over a fixed time span, so every anchor gets the same
// noise bandwidth no matter how many beacons it happens to catch.
#define WIN          32          // ring slots
#define RSSI_WIN_MS  2000
#define RSSI_MIN_N   2           // fewer than this in the window -> ignore the anchor (WiFi scans are slow)
#define EMA_ALPHA    0.35f

// Position filter: 2-state EKF [x, y]. A step moves the estimate along the
// compass heading, a WiFi fix corrects it. There is no velocity state: the
// step displacement IS the motion model, so nothing is counted twice.
#define CEN_ALPHA    0.55f       // $POS CEN display only (EMA of the raw centroid)
#define EKF_R_MIN    1.0f        // m^2, floor on the measurement variance (1 m)
#define EKF_R_MAX    9.0f        // m^2 (3 m), cap when the trilateration fit is poor
#define GATE_CHI2    9.21f       // 99% chi-square, 2 dof: reject a fix outside this
#define EKF_REJ_RESET 3          // consecutive rejects -> re-seed onto the fix
#define EKF_AGREE_M  2.5f        // m, the last two fixes must agree this closely

// PDR: one step = stepLen along the compass heading. stepLen starts at
// STEP_LEN_M and can be measured on a 3 m walk with the serial commands.
#define PDR_ENABLE          1
#define STEP_LEN_M          0.50f  // m per step, default until measured
#define STEP_CAL_M          3.0f   // m, the measured walk for the 'c' ... 'e' calibration
#define STEP_LEN_SIGMA      0.12f  // m, per-step length uncertainty
#define HEADING_SIGMA_DEG   10.0f  // deg, compass heading uncertainty per step
#define PDR_HEADING_OFFSET  0.0f   // deg, device forward vs walking direction
#define PDR_Q_STEP          0.03f  // m^2 per step, drift the model does not know
#define PDR_REQUIRE_CALIB   0      // no PDR until the magnetometer is calibrated
#define STEP_LOW_G          0.03f  // g, trough that arms the detector
#define STEP_HIGH_G         0.08f  // g, peak that fires a step
#define STEP_CONFIRM        2      // steps in a row before PDR moves the position
#define STEP_MIN_MS         320    // ms, fastest believable cadence (3.1 steps/s)
#define STEP_TIMEOUT_MS     1200   // ms, no step for this long = standing still

// Waypoint guidance: aim from the fused position at the next point.
// short: no hysteresis, so the turn message can chatter at a threshold.
#define NAV_ENABLE          1
#define ARRIVE_HOLD_MS      1000   // inside a waypoint's radius this long before advancing
#define STRAIGHT_TOL        25.0f  // deg, inside this = GO STRAIGHT
#define TURN_AROUND_ERR     135.0f // deg, beyond this = TURN AROUND
#define WRONG_ERR           100.0f // deg, beyond this for WRONG_HOLD_MS = wrong way
#define WRONG_HOLD_MS       2000

#define PRINT_MS     250
#define STALE_MS     2000
#define USE_TOP_N    4
#define MIN_BEACONS  3
#define GN_ITERS     12
#define ROBUST_SIGMA 0.8f        // m, IRLS cutoff (only used with 4+ anchors)
#define RMS_WARN     2.0f
#define W_EXP        2.0f

// Fused position source: 1 = the $POS CEN centroid, 0 = trilateration
#define POS_SOURCE_CENTROID 1

// ---------------- 3. Output switches ----------------
#define SEND_PYTHON    1        // machine lines for the Python program
#define SHOW_TABLE     0         // human-readable anchor table
#define SHOW_POSITION  0         // human-readable position line
#define MAP_SEND_MS    3000
#define SCAN_DEBUG     0         // print every AP the radio hears, once per second (viewer ignores '#')

// ---------------- 4. Compass + step detector (CMPS12 on I2C) ----------------
// The CMPS12 gives an absolute tilt-compensated bearing (0 = north, clockwise)
// and a 3-axis accelerometer. The bearing drives PDR and the arrow; |a| drives
// the step detector. No gyro integration, no boot bias calibration.
#define COMPASS_ENABLE   1
#define I2C_SDA          8        // CMPS12 pin 2 (SDA)
#define I2C_SCL          9        // CMPS12 pin 3 (SCL)
#define CMPS12_ADDR      0x60     // 7-bit address (0xC0 in 8-bit notation)
#define READ_LEN         31       // registers 0x00..0x1E, one burst
#define I2C_CLOCK        100000   // CMPS12 clock-stretches; 400 kHz is risky
#define COMPASS_PERIOD_MS 10      // 100 Hz sampling
#define MAP_Y_BEARING    100.0f   // compass bearing of map +Y; map +X = this + 90
#define FLIP_MODE        1        // 0 upright, 1 side-axis flip, 2 upside down (+180)
#define ACC_LSB_PER_MS2  100.0f   // BNO055 default: 100 LSB = 1 m/s^2
#define ACC_BASELINE_A   0.01f    // per 10 ms sample; ~1 s |a| baseline for the detector
#define DEV_PEAK_DECAY   0.99f    // per 10 ms sample; $DBG display only
#define FUS_MS           100      // $FUS output period
#define DEG2RAD          0.017453293f

struct Samp { int8_t rssi; uint32_t ms; };

// One entry per MAP_ANCHORS row, same order. WiFi results are consumed in
// loop(), so unlike the BLE version there is no ISR and no mutex.
struct Anchor {
  bool     seen = false;
  Samp     buf[WIN];
  uint8_t  head = 0;
  uint8_t  count = 0;
  int      lastRssi = 0;
  uint32_t lastMs = 0;
  uint32_t pkts = 0;
  float    ema = 0;
  bool     emaInit = false;
};
Anchor anchors[MAP_N];

// NOTE: must be defined before any function (Arduino auto-prototypes).
struct Cand { uint8_t id; float rssi; float x, y; float d; };

// 2-state EKF: position plus its symmetric 2x2 covariance. Declared here so the
// auto-generated prototypes below stay valid.
struct EKF2 { float x, y, p00, p01, p11; bool init; };
EKF2 ekf = {0, 0, 1, 0, 1, false};

uint32_t stepCount = 0;        // steps since boot, sent in $FUS
uint32_t lastStepMs = 0;
bool     stepArmed = false;    // a trough was seen; waiting for the peak
float    stepBounce = 0;       // |a| - slow baseline, g
float    accSlow = 1.0f;       // slow |a| baseline, g
bool     accSlowInit = false;
float    stepLen = STEP_LEN_M; // m per step, replaced by the serial calibration
uint8_t  stepRun = 0;          // steps in a row, for STEP_CONFIRM
Preferences prefs;             // keeps the measured step length over a reset

// Filter health, mirrored into $EKF.
uint8_t  rejStreak = 0;        // consecutive rejected fixes
bool     ekfAccepted = true;
float    ekfEx = 0, ekfEy = 0, ekfD2 = 0;
float    fixX[2] = {0, 0}, fixY[2] = {0, 0};
uint8_t  fixN = 0;

// Serial step-length calibration: 'c' starts, 'e' ends over STEP_CAL_M metres.
uint32_t calBaseSteps = 0;
bool     stepCalBusy = false;

// Waypoint route state.
int      wpIdx = 0;              // current target index in WAYPOINTS
bool     routeDone = false;
uint32_t arriveSince = 0;        // inside the current waypoint's radius since
uint32_t wrongSince = 0;         // heading wrong since

// Forward declarations: keep the file compiling with and without the IDE's
// generated prototypes.
float headingDeg();
void  pdrStep();
void  ekfInit(float zx, float zy, float r);
bool  ekfUpdate(float zx, float zy, float r);
void  clampPos(float& x, float& y);
void  pollSerial();
void  pushFix(float zx, float zy);
bool  fixesAgree();
void  navRestart();
void  navUpdate();

// ---------- async scan ----------
bool scanBusy = false;

void startScan() {
  // args: async, show_hidden, passive, ms_per_channel, channel
  scanBusy = (WiFi.scanNetworks(true, false, SCAN_PASSIVE, SCAN_MS, WIFI_CHANNEL) == WIFI_SCAN_RUNNING);
}

// Pull the finished scan into the anchor buffers, then start the next one.
// One sample per anchor per scan, even if two APs share an SSID.
void pollScan() {
  if (!scanBusy) { startScan(); return; }

  int16_t n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return;
  if (n < 0) n = 0;                       // WIFI_SCAN_FAILED

  uint32_t now = millis();
  bool seen[MAP_N] = {false};
  for (int i = 0; i < n; i++) {
    String  ssid = WiFi.SSID(i);
    int32_t rssi = WiFi.RSSI(i);
    for (int a = 0; a < MAP_N; a++) {
      if (seen[a] || ssid != MAP_ANCHORS[a].ssid) continue;
      Anchor& an = anchors[a];
      an.buf[an.head] = { (int8_t)rssi, now };
      an.head = (an.head + 1) % WIN;
      if (an.count < WIN) an.count++;
      an.lastRssi = rssi;
      an.lastMs = now;
      an.pkts++;
      an.seen = true;
      seen[a] = true;
    }
  }
#if SCAN_DEBUG
  static uint32_t lastDumpMs = 0;
  if (now - lastDumpMs >= 1000) {
    lastDumpMs = now;
    Serial.printf("# scan ch%d: %d AP(s)", WIFI_CHANNEL, (int)n);
    for (int i = 0; i < n; i++)
      Serial.printf(" ['%s' %d ch%d]", WiFi.SSID(i).c_str(), (int)WiFi.RSSI(i), (int)WiFi.channel(i));
    Serial.println();
    Serial.print("# anchors:");
    for (int a = 0; a < MAP_N; a++)
      Serial.printf(" A%u%s(buffered %u)", (unsigned)MAP_ANCHORS[a].id,
                    seen[a] ? "=hit" : "=---", (unsigned)anchors[a].count);
    Serial.println();
  }
#endif
  WiFi.scanDelete();
  startScan();
}

// ---------- helpers ----------
// Median of the samples newer than RSSI_WIN_MS. The ring is time-ordered, so
// walking backwards can stop at the first sample that is too old.
int medianRecent(const Anchor& b, uint32_t now, uint8_t& used) {
  int8_t t[WIN];
  used = 0;
  for (uint8_t i = 0; i < b.count; i++) {
    uint8_t k = (uint8_t)((b.head + WIN - 1 - i) % WIN);   // newest -> oldest
    if (now - b.buf[k].ms > RSSI_WIN_MS) break;
    t[used++] = b.buf[k].rssi;
  }
  for (uint8_t i = 1; i < used; i++) {
    int8_t k = t[i]; int j = i - 1;
    while (j >= 0 && t[j] > k) { t[j + 1] = t[j]; j--; }
    t[j + 1] = k;
  }
  return used ? t[used / 2] : 0;
}

float rssiToDistance(float rssi, int txAt1m, float n) {
  float d = powf(10.0f, ((float)txAt1m - rssi) / (10.0f * n));
  if (d < D_MIN) d = D_MIN;
  if (d > D_MAX) d = D_MAX;
  return d;
}

float horizontalDistance(float d3, float anchorZ) {
#if USE_HEIGHT
  float dz = anchorZ - RECEIVER_Z;
  float h2 = d3 * d3 - dz * dz;
  return (h2 > D_MIN * D_MIN) ? sqrtf(h2) : D_MIN;
#else
  (void)anchorZ;
  return d3;
#endif
}

void centroid(const Cand* c, int n, float& x, float& y) {
  float best = c[0].rssi, sw = 0, sx = 0, sy = 0;
  for (int i = 0; i < n; i++) {
    float w = powf(10.0f, (c[i].rssi - best) / (10.0f * W_EXP));
    sw += w; sx += w * c[i].x; sy += w * c[i].y;
  }
  x = sx / sw; y = sy / sw;
}

bool trilaterate(const Cand* c, int n, float& x, float& y, float& rms) {
  float x0 = x, y0 = y;
  bool ok = true;
  for (int it = 0; it < GN_ITERS; it++) {
    float a11 = 0, a12 = 0, a22 = 0, g1 = 0, g2 = 0;
    for (int i = 0; i < n; i++) {
      float dx = x - c[i].x, dy = y - c[i].y;
      float r = sqrtf(dx * dx + dy * dy);
      if (r < 0.05f) r = 0.05f;
      float res = r - c[i].d;
      float jx = dx / r, jy = dy / r;
      // variance grows with distance, so weight by 1/d^2 ...
      float w = 1.0f / (c[i].d * c[i].d + 0.25f);
      // ... and after a few steps downweight ranges that disagree (Cauchy IRLS).
      // Only with redundancy: on 3 anchors, dropping one leaves 2 and the solve
      // slides along their circle intersection instead of improving.
      // short: fixed sigma, upgrade to per-range sigma if calibration improves.
      if (it >= 3 && n >= 4) { float u = res / ROBUST_SIGMA; w /= (1.0f + u * u); }
      a11 += w * jx * jx; a12 += w * jx * jy; a22 += w * jy * jy;
      g1  += w * jx * res; g2  += w * jy * res;
    }
    float det = a11 * a22 - a12 * a12;
    if (fabsf(det) < 1e-4f) { ok = false; break; }
    float sx = (-a22 * g1 + a12 * g2) / det;
    float sy = ( a12 * g1 - a11 * g2) / det;
    float s2 = sx * sx + sy * sy;
    if (s2 > 4.0f) { float f = 2.0f / sqrtf(s2); sx *= f; sy *= f; s2 = 4.0f; }
    x += sx; y += sy;
    if (s2 < 1e-4f) break;
  }
  if (!ok) { x = x0; y = y0; }
  // Always report the residual of the point actually returned, so a rejected
  // solve shows as a large rms instead of a flattering 0.00.
  float s = 0;
  for (int i = 0; i < n; i++) {
    float dx = x - c[i].x, dy = y - c[i].y;
    float e = sqrtf(dx * dx + dy * dy) - c[i].d;
    s += e * e;
  }
  rms = sqrtf(s / n);
  return ok;
}

// ---------- compass ----------
bool     compassOk = false;
uint8_t  calibPrinted = 0xFF;  // last calibration byte reported (0xFF = none yet)
bool     calibSaved = false;   // stored to the CMPS12 EEPROM this session
uint8_t  calib = 0;            // latest calibration byte, sent in $DBG
bool     moving = false;       // a step within STEP_TIMEOUT_MS
float    aMag = 1.0f;          // |a| in g, for $DBG
float    bearing = 0;          // 0..360 deg, 0 = north, clockwise, after FLIP_MODE
float    devPeak = 0;          // leaky peak of |stepBounce|, for $DBG
uint32_t lastCompassMs = 0;
uint32_t lastFusMs = 0;

// One 31-byte burst, then the same axis/sign correction as CMPS12.ino.
// Returns the bearing in [0, 360), the accelerometer in m/s^2 and the
// calibration byte (all zeroes = the module is not calibrated).
bool readCompass(float& outBearing, int16_t acc[3], uint8_t& outCalib, uint8_t& version) {
  uint8_t buf[READ_LEN];
  Wire.beginTransmission(CMPS12_ADDR);
  Wire.write(0x00);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((uint8_t)CMPS12_ADDR, (uint8_t)READ_LEN) != READ_LEN) return false;
  for (int i = 0; i < READ_LEN; i++) buf[i] = Wire.read();

  version = buf[0];
  outBearing = ((buf[2] << 8) | buf[3]) / 10.0f;   // 0..3599 -> 0..359.9
  for (int i = 0; i < 3; i++)
    acc[i] = (int16_t)((buf[12 + i * 2] << 8) | buf[13 + i * 2]);
  outCalib = buf[30];

#if FLIP_MODE == 1
  acc[1] = -acc[1]; acc[2] = -acc[2];       // rolled over the forward axis
#elif FLIP_MODE == 2
  acc[0] = -acc[0]; acc[2] = -acc[2];       // upside down: the arrow points backward
  outBearing += 180.0f;
  if (outBearing >= 360.0f) outBearing -= 360.0f;
#endif
  return true;
}

// Calibration status: one line whenever it changes (all 3s = fully calibrated).
void printCalib(uint8_t cal) {
  Serial.printf("CMPS12: calibration %d,%d,%d,%d (sys,gyro,acc,mag) -> %s\n",
                (cal >> 6) & 3, (cal >> 4) & 3, (cal >> 2) & 3, cal & 3,
                cal == 0xFF ? "CALIBRATED" : "NOT CALIBRATED");
}

// Store the current profile in the CMPS12 EEPROM (datasheet: 0xF0,0xF5,0xF6 to
// the command register, 20 ms apart). It reloads automatically after a reset.
void saveCalib() {
  for (uint8_t cmd : {0xF0, 0xF5, 0xF6}) {
    Wire.beginTransmission(CMPS12_ADDR);
    Wire.write(0x00);                        // command register
    Wire.write(cmd);
    Wire.endTransmission();
    delay(20);                               // required between bytes
  }
  Serial.println("CMPS12: calibration profile stored in EEPROM");
}

bool compassBegin() {
  Wire.begin(I2C_SDA, I2C_SCL);
  Wire.setClock(I2C_CLOCK);
  Wire.setTimeOut(50);            // the CMPS12 clock-stretches

  float b;
  int16_t acc[3];
  uint8_t cal, ver;
  if (!readCompass(b, acc, cal, ver)) return false;
  Serial.printf("CMPS12: version %u  bearing %.1f\n", ver, b);
  calibPrinted = cal;
  printCalib(cal);
  return true;
}

// Called every pass through loop(); does its own 100 Hz gating.
void compassPoll() {
  if (!COMPASS_ENABLE || !compassOk) return;
  uint32_t t = millis();
  if (t - lastCompassMs < COMPASS_PERIOD_MS) return;
  lastCompassMs = t;

  int16_t acc[3];
  uint8_t cal, ver;
  if (!readCompass(bearing, acc, cal, ver)) {
    // Dead bus: let the display decay, but keep the last position estimate.
    devPeak *= DEV_PEAK_DECAY;
    moving = false;
    stepRun = 0;
    return;
  }
  if (cal == 0xFF && !calibSaved) { calibSaved = true; saveCalib(); }
  if (cal != calibPrinted) { calibPrinted = cal; printCalib(cal); }
  calib = cal;

  // Step detector on |a|, so it does not care how the tag is held. A slow
  // baseline removes gravity and tilt; what is left is the walking bounce.
  // A trough arms it, the next peak above STEP_HIGH_G fires exactly one step.
  const float ms2ToG = 1.0f / (ACC_LSB_PER_MS2 * 9.80665f);
  float ax = acc[0] * ms2ToG, ay = acc[1] * ms2ToG, az = acc[2] * ms2ToG;
  aMag = sqrtf(ax * ax + ay * ay + az * az);
  if (!accSlowInit) { accSlow = aMag; accSlowInit = true; }
  accSlow += ACC_BASELINE_A * (aMag - accSlow);
  stepBounce = aMag - accSlow;
  devPeak *= DEV_PEAK_DECAY;
  if (fabsf(stepBounce) > devPeak) devPeak = fabsf(stepBounce);

  if (stepBounce < -STEP_LOW_G) stepArmed = true;
  if (stepArmed && stepBounce > STEP_HIGH_G && t - lastStepMs >= STEP_MIN_MS) {
    stepArmed = false;
    lastStepMs = t;
    stepCount++;
    if (stepRun < 255) stepRun++;
    // One hand shake alone moves nothing; two steps in a row do.
    if (stepRun >= STEP_CONFIRM) pdrStep();
  }
  moving = (t - lastStepMs) < STEP_TIMEOUT_MS;
  if (!moving) stepRun = 0;
}

// Math heading for $FUS: 0 = map +X, counter-clockwise. The compass bearing is
// 0 = north, clockwise, so map +Y (bearing MAP_Y_BEARING) is +90 and map +X is
// MAP_Y_BEARING + 90 (202 for 112).
float headingDeg() {
  float h = (MAP_Y_BEARING + 90.0f) - bearing;
  while (h > 180.0f) h -= 360.0f;
  while (h < -180.0f) h += 360.0f;
  return h;
}

// ---------------- waypoint navigation ----------------
float wrap180(float a) {
  while (a > 180.0f) a -= 360.0f;
  while (a < -180.0f) a += 360.0f;
  return a;
}

// Compass bearing (0 = north, clockwise) from the fused position to a point.
// Same map convention as headingDeg(): map +Y is MAP_Y_BEARING, and a bearing
// grows clockwise, so the angle from +Y is atan2(dx, dy), not atan2(dy, dx).
float bearingTo(float x, float y) {
  float b = MAP_Y_BEARING + atan2f(x - ekf.x, y - ekf.y) * (180.0f / (float)M_PI);
  while (b >= 360.0f) b -= 360.0f;
  while (b < 0.0f) b += 360.0f;
  return b;
}

const char* navInstruction(float err) {
  float a = fabsf(err);
  if (a <= STRAIGHT_TOL)    return "GO STRAIGHT";
  if (a >= TURN_AROUND_ERR) return "TURN AROUND";
  return err > 0 ? "TURN RIGHT" : "TURN LEFT";
}

void navRestart() {
  wpIdx = 0; routeDone = false; arriveSince = 0; wrongSince = 0;
  Serial.println(">> Route restarted at waypoint 1");
}

// ---------------- position filter: 2-state EKF with PDR ----------------
// A step moves the estimate by stepLen along the heading, and the heading
// error becomes a sideways variance. A WiFi fix is the measurement update.

void ekfInit(float zx, float zy, float r) {
  ekf.x = zx; ekf.y = zy;
  ekf.p00 = r; ekf.p01 = 0; ekf.p11 = r;
  ekf.init = true;
}

// The last two fixes, whatever the filter did with them. Used to tell a real
// move from a single wild measurement.
void pushFix(float zx, float zy) {
  fixX[1] = fixX[0]; fixY[1] = fixY[0];
  fixX[0] = zx;      fixY[0] = zy;
  if (fixN < 2) fixN++;
}

bool fixesAgree() {
  return fixN >= 2 && hypotf(fixX[0] - fixX[1], fixY[0] - fixY[1]) < EKF_AGREE_M;
}

bool ekfUpdate(float zx, float zy, float r) {
  if (!ekf.init) { ekfInit(zx, zy, r); rejStreak = 0; ekfAccepted = true; return true; }
  float ex = zx - ekf.x, ey = zy - ekf.y;
  ekfEx = ex; ekfEy = ey;
  float s00 = ekf.p00 + r, s01 = ekf.p01, s11 = ekf.p11 + r;
  float det = s00 * s11 - s01 * s01;
  if (det < 1e-6f) { ekfD2 = 0; ekfAccepted = false; return false; }
  float inv = 1.0f / det;
  // Mahalanobis gate: rejects a fix that disagrees with both the estimate and
  // its own variance. After PDR drift P is large, so the gate opens by itself.
  float d2 = (ex * (s11 * ex - s01 * ey) + ey * (s00 * ey - s01 * ex)) * inv;
  ekfD2 = d2;
  if (d2 > GATE_CHI2) {
    // A gate that only rejects is a trap: after enough false steps the estimate
    // is too far for any fix to pass, so it never recovers. Re-seed onto the
    // fix, but only when the last two fixes agree, so one wild centroid jump
    // cannot yank the position.
    if (++rejStreak >= EKF_REJ_RESET && fixesAgree()) {
      ekfInit(zx, zy, r);
      rejStreak = 0;
      ekfAccepted = true;
      Serial.printf("EKF: re-seeded on the WiFi fix after %u rejects (d2 %.1f)\n",
                    (unsigned)EKF_REJ_RESET, d2);
      return true;
    }
    ekfAccepted = false;
    return false;
  }
  rejStreak = 0;
  // K = P * S^-1
  float k00 = (ekf.p00 * s11 - ekf.p01 * s01) * inv;
  float k01 = (ekf.p01 * s00 - ekf.p00 * s01) * inv;
  float k10 = (ekf.p01 * s11 - ekf.p11 * s01) * inv;
  float k11 = (ekf.p11 * s00 - ekf.p01 * s01) * inv;
  ekf.x += k00 * ex + k01 * ey;
  ekf.y += k10 * ex + k11 * ey;
  // P = (I - K) P
  float p00 = (1.0f - k00) * ekf.p00 - k01 * ekf.p01;
  float p01 = (1.0f - k00) * ekf.p01 - k01 * ekf.p11;
  float p11 = -k10 * ekf.p01 + (1.0f - k11) * ekf.p11;
  ekf.p00 = fmaxf(p00, 1e-4f);
  ekf.p01 = p01;
  ekf.p11 = fmaxf(p11, 1e-4f);
  // Keep P positive definite; otherwise det < 0 next time and the filter
  // silently stops accepting fixes.
  float lim = sqrtf(ekf.p00 * ekf.p11);
  if (ekf.p01 > lim) ekf.p01 = lim;
  else if (ekf.p01 < -lim) ekf.p01 = -lim;
  ekfAccepted = true;
  return true;
}

void pdrStep() {
#if PDR_ENABLE
  if (!ekf.init) return;               // nowhere to move until the first fix
#if PDR_REQUIRE_CALIB
  // An uncalibrated magnetometer can jump tens of degrees, which throws the
  // estimate far away. Until it calibrates, WiFi-only is the safe fallback.
  if ((calib & 0x03) != 3) return;
#endif
  float h = (headingDeg() + PDR_HEADING_OFFSET) * DEG2RAD;
  float c = cosf(h), s = sinf(h);
  ekf.x += stepLen * c;
  ekf.y += stepLen * s;
  // heading error pushes sideways, step length error along the step
  float sh = HEADING_SIGMA_DEG * DEG2RAD;
  float along = STEP_LEN_SIGMA * STEP_LEN_SIGMA;
  float side  = stepLen * sh; side *= side;
  // PDR_Q_STEP keeps P honest about drift the model does not know, so the gate
  // reopens after moderate error instead of only after a huge one.
  ekf.p00 += along * c * c + side * s * s + PDR_Q_STEP;
  ekf.p01 += (along - side) * c * s;
  ekf.p11 += along * s * s + side * c * c + PDR_Q_STEP;
#endif
}

void clampPos(float& x, float& y) {
#if CLAMP_TO_ROOM
  if (x < ROOM_MIN_X) x = ROOM_MIN_X;
  if (x > ROOM_MAX_X) x = ROOM_MAX_X;
  if (y < ROOM_MIN_Y) y = ROOM_MIN_Y;
  if (y > ROOM_MAX_Y) y = ROOM_MAX_Y;
#else
  (void)x; (void)y;
#endif
}

void emitFus() {
  if (!COMPASS_ENABLE || !compassOk || !ekf.init) return;
  uint32_t t = millis();
  if (t - lastFusMs < FUS_MS) return;
  lastFusMs = t;
  float ox = ekf.x, oy = ekf.y;
  clampPos(ox, oy);
  float sig = sqrtf(ekf.p00 + ekf.p11);       // 1-sigma radius
  Serial.printf("$FUS,%lu,%.2f,%.2f,%.1f,%d,%.2f\n", (unsigned long)t, ox, oy,
                headingDeg(), (int)stepCount, sig);
}

// Guidance: aim from the fused position at the next waypoint. Called at the
// PRINT_MS cadence even when WiFi gave no fix, so PDR alone keeps it alive.
void navUpdate() {
  if (!NAV_ENABLE || !compassOk) return;
  static bool warned = false;
  if (!ekf.init) {
    if (!warned) { warned = true; Serial.println("NAV: waiting for the first WiFi fix"); }
    return;
  }
  warned = false;
  uint32_t now = millis();

  if (routeDone) {
    Serial.printf("ROUTE COMPLETE  (heading %.0f, send 'r' to restart)\n", bearing);
#if SEND_PYTHON
    Serial.printf("$NAV,%lu,%.1f,%.1f,0.0,%d,%d,0.00,1,ROUTE COMPLETE\n",
                  (unsigned long)now, bearing, bearing, WP_N - 1, WP_N);
#endif
    return;
  }

  const Waypoint& wp = WAYPOINTS[wpIdx];
  float dx = wp.x - ekf.x, dy = wp.y - ekf.y;
  float dist = sqrtf(dx * dx + dy * dy);
  float brg  = bearingTo(wp.x, wp.y);
  float err  = wrap180(brg - bearing);          // + = target is to the right
  const char* msg = navInstruction(err);

  // Arrival: inside this point's radius for ARRIVE_HOLD_MS, so one noisy fix
  // cannot skip it. Via points use a loose radius, the destination a tighter one.
  if (dist <= wp.arrive) {
    if (arriveSince == 0) arriveSince = now;
    else if (now - arriveSince >= ARRIVE_HOLD_MS) {
      Serial.printf("*** ARRIVED at %s (%d/%d) ***\n", wp.name, wpIdx + 1, WP_N);
#if SEND_PYTHON
      Serial.printf("$EVT,Arrived at %s\n", wp.name);
#endif
      arriveSince = 0; wrongSince = 0;
      wpIdx++;
      if (wpIdx >= WP_N) {
        wpIdx = WP_N - 1;
        routeDone = true;
        Serial.println("*** ROUTE COMPLETE ***");
      } else {
        Serial.printf("Next: %s (%d/%d) at (%.1f, %.1f), arrive %.1f m\n",
                      WAYPOINTS[wpIdx].name, wpIdx + 1, WP_N, WAYPOINTS[wpIdx].x,
                      WAYPOINTS[wpIdx].y, WAYPOINTS[wpIdx].arrive);
      }
      return;
    }
    msg = "ARRIVING...";
  } else {
    arriveSince = 0;
    // Wrong direction: heading far from the bearing for a while.
    if (fabsf(err) > WRONG_ERR) { if (wrongSince == 0) wrongSince = now; }
    else wrongSince = 0;
    if (wrongSince != 0 && now - wrongSince >= WRONG_HOLD_MS) msg = "WRONG DIRECTION";
  }

  Serial.printf("%s %d/%d -> (%.1f, %.1f) | %.1f m | head %3.0f | brg %3.0f | err %+4.0f | %s\n",
                wp.name, wpIdx + 1, WP_N, wp.x, wp.y, dist, bearing, brg, err, msg);
#if SEND_PYTHON
  // $NAV,ms,heading,bearing,err,leg,total,dist,state,msg   (compass deg, + = right)
  Serial.printf("$NAV,%lu,%.1f,%.1f,%.1f,%d,%d,%.2f,0,%s\n",
                (unsigned long)now, bearing, brg, err, wpIdx, WP_N, dist, msg);
#endif
}

// Step-length calibration over a measured walk: send 'c', walk STEP_CAL_M
// metres normally, send 'e'. Prints the new stepLen and stores it in NVS, so it
// survives a reset. 'r' restarts the waypoint route.
void pollSerial() {
  while (Serial.available()) {
    int c = Serial.read();
    if (c == 'c' || c == 'C') {
      calBaseSteps = stepCount;
      stepCalBusy = true;
      Serial.printf("STEP CAL: walk %.1f m now, then send 'e'\n", STEP_CAL_M);
    } else if (c == 'e' || c == 'E') {
      if (!stepCalBusy) { Serial.println("STEP CAL: send 'c' first"); continue; }
      stepCalBusy = false;
      uint32_t n = stepCount - calBaseSteps;
      if (n == 0) { Serial.println("STEP CAL: 0 steps, nothing changed"); continue; }
      stepLen = STEP_CAL_M / (float)n;
      prefs.putFloat("step", stepLen);
      Serial.printf("STEP CAL: %lu steps in %.1f m -> stepLen %.3f m (stored)\n",
                    (unsigned long)n, STEP_CAL_M, stepLen);
    } else if (c == 'r' || c == 'R') {
      navRestart();
    }
  }
}

// ---------- setup / loop ----------
void setup() {
#if ARDUINO_USB_CDC_ON_BOOT && ARDUINO_USB_MODE
  Serial.setTxBufferSize(2048);   // HWCDC only: must be before begin()
#endif
  Serial.begin(115200);
  delay(1000);
  prefs.begin("pdr", false);
  stepLen = prefs.getFloat("step", STEP_LEN_M);
  Serial.println("\nWiFi NAV + PDR - waypoint guidance (ESP32-S3)");
  Serial.printf("  channel %d   anchors in map: %d   receiver height %.2f m   height correction %s\n",
                WIFI_CHANNEL, MAP_N, RECEIVER_Z, USE_HEIGHT ? "ON" : "OFF");
  Serial.printf("  position source: %s\n", POS_SOURCE_CENTROID ? "centroid" : "trilateration");
  Serial.printf("  PDR: %s   step %.2f m   heading sigma %.0f deg\n",
                PDR_ENABLE ? "ON" : "OFF", stepLen, HEADING_SIGMA_DEG);
#if PDR_ENABLE
  Serial.printf("  step length: send 'c', walk %.1f m, send 'e'   (PDR needs calibrated mag: %s)\n",
                STEP_CAL_M, PDR_REQUIRE_CALIB ? "yes" : "no");
#endif
  for (int i = 0; i < MAP_N; i++)
    Serial.printf("  A%u %-9s at (%.1f, %.1f) m   height %.2f m   N %.2f   rssi1m %d\n",
                  (unsigned)MAP_ANCHORS[i].id, MAP_ANCHORS[i].ssid, MAP_ANCHORS[i].x,
                  MAP_ANCHORS[i].y, MAP_ANCHORS[i].z, MAP_ANCHORS[i].n, MAP_ANCHORS[i].rssi1m);
#if NAV_ENABLE
  Serial.print("  route:");
  for (int i = 0; i < WP_N; i++)
    Serial.printf("%s%s(%.1f, %.1f, arrive %.1f m)", i ? " -> " : " ",
                  WAYPOINTS[i].name, WAYPOINTS[i].x, WAYPOINTS[i].y, WAYPOINTS[i].arrive);
  Serial.printf("   straight +-%.0f deg   'r' restarts\n", STRAIGHT_TOL);
#endif

  if (COMPASS_ENABLE) {
    compassOk = compassBegin();
    Serial.println(compassOk ? "CMPS12: ok, heading + step detection enabled"
                             : "CMPS12: not found, no heading and no PDR steps");
  }

  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  startScan();
#if SCAN_DEBUG
  Serial.printf("# scan start: %s\n", scanBusy ? "running" : "failed, will retry");
#endif

#if ARDUINO_USB_CDC_ON_BOOT
  Serial.setTxTimeoutMs(0);      // native USB: never block when the PC stops reading
#endif
}

uint32_t lastPrint = 0, lastMap = 0;
bool  cenInit = false;
float cenX = 0, cenY = 0;
uint32_t lastDbgMs = 0, lastEkfMs = 0;

void loop() {
  pollScan();
  compassPoll();
  pollSerial();
  emitFus();

  if (millis() - lastPrint < PRINT_MS) { delay(1); return; }
  uint32_t now = millis();
#if SHOW_TABLE
  float dt = (now - lastPrint) / 1000.0f;   // packet rate column only
#endif
  lastPrint = now;

#if SEND_PYTHON
  if (now - lastDbgMs >= 500) {
    lastDbgMs = now;
    Serial.printf("$DBG,%lu,%d,%.3f,%.2f,%.1f,%u\n", (unsigned long)now, moving ? 1 : 0,
                  devPeak, aMag, bearing, (unsigned)calib);
    // The CMPS12 calibration byte packs four 2-bit scores, 3 = calibrated.
    Serial.printf("$CAL,%lu,%u,%u,%u,%u,%u\n", (unsigned long)now, (unsigned)calib,
                  (unsigned)((calib >> 6) & 3), (unsigned)((calib >> 4) & 3),
                  (unsigned)((calib >> 2) & 3), (unsigned)(calib & 3));
  }
  // What the last WiFi fix did, so a rejection is visible instead of inferred.
  if (now - lastEkfMs >= 500) {
    lastEkfMs = now;
    Serial.printf("$EKF,%lu,%.2f,%.2f,%.1f,%d,%u,%.2f\n", (unsigned long)now,
                  ekfEx, ekfEy, ekfD2, ekfAccepted ? 1 : 0, (unsigned)rejStreak,
                  sqrtf(ekf.p00 + ekf.p11));
  }
  if (lastMap == 0 || now - lastMap >= MAP_SEND_MS) {
    lastMap = now;
    for (int i = 0; i < MAP_N; i++)
      Serial.printf("$MAP,%u,%.2f,%.2f\n", (unsigned)MAP_ANCHORS[i].id,
                    MAP_ANCHORS[i].x, MAP_ANCHORS[i].y);
#if NAV_ENABLE
    for (int i = 0; i < WP_N; i++)
      Serial.printf("$WP,%d,%s,%.2f,%.2f,%.2f\n", i, WAYPOINTS[i].name,
                    WAYPOINTS[i].x, WAYPOINTS[i].y, WAYPOINTS[i].arrive);
    Serial.printf("$CFG,%.1f\n", MAP_Y_BEARING);
#endif
  }
#endif

#if NAV_ENABLE
  navUpdate();     // before the early return: PDR alone still gives guidance
#endif

  Cand cand[MAP_N];
  int nc = 0;
  int   nearId   = -1;
  float nearRssi = -999.0f;
  float nearD    = 0;
  float bestD    = 1e9f;

#if SHOW_TABLE
  Serial.println("------------------------------------------------------------------");
  Serial.println("ID | raw  | median | smooth | dist(m) | map(m) | pkt/s | age(ms) | status");
#endif

  for (int i = 0; i < MAP_N; i++) {
    const AnchorDef& def = MAP_ANCHORS[i];
    Anchor& b = anchors[i];
#if SHOW_TABLE
    uint32_t pkts = b.pkts;
#endif
    b.pkts = 0;

    if (!b.seen) continue;

    uint32_t age = now - b.lastMs;
    if (age > STALE_MS) {
      b.count = 0; b.head = 0; b.emaInit = false;
#if SHOW_TABLE
      Serial.printf("%2u |  --  |   --   |   --   |   --    |   --   |  --   | %7lu | LOST\n",
                    (unsigned)def.id, (unsigned long)age);
#endif
      continue;
    }

    uint8_t used = 0;
    int med = medianRecent(b, now, used);
    if (used < RSSI_MIN_N) continue;     // too few fresh samples to trust

    float sm = b.emaInit ? (EMA_ALPHA * med + (1.0f - EMA_ALPHA) * b.ema) : (float)med;
    b.ema = sm;
    b.emaInit = true;

    float d  = rssiToDistance(sm, def.rssi1m, def.n);
    float dH = horizontalDistance(d, def.z);

    if (dH < bestD) {
      bestD = dH; nearId = def.id; nearRssi = sm; nearD = d;
    }

#if SEND_PYTHON
    Serial.printf("$BCN,%d,%.1f,%.2f\n", (int)def.id, sm, dH);
#endif
#if SHOW_TABLE
    Serial.printf("%2u | %4d | %6d | %6.1f | %7.2f | %6.2f | %5.1f | %7lu | ok\n",
                  (unsigned)def.id, b.lastRssi, med, sm, d, dH, pkts / dt, (unsigned long)age);
#endif

    cand[nc].id = def.id; cand[nc].rssi = sm; cand[nc].x = def.x; cand[nc].y = def.y; cand[nc].d = dH;
    nc++;
  }

#if SHOW_TABLE || SHOW_POSITION
  if (nearId >= 0) Serial.printf("Nearest anchor: A%d  (%.1f dBm, ~%.2f m)\n", nearId, nearRssi, nearD);
  else             Serial.println("Nearest anchor: none heard");
#endif
  (void)nearId; (void)nearRssi; (void)nearD;

#if !SHOW_POSITION && !SEND_PYTHON
  return;
#endif

  for (int i = 1; i < nc; i++) {
    Cand k = cand[i]; int j = i - 1;
    while (j >= 0 && cand[j].rssi < k.rssi) { cand[j + 1] = cand[j]; j--; }
    cand[j + 1] = k;
  }

  int use = nc < USE_TOP_N ? nc : USE_TOP_N;
  if (use < MIN_BEACONS) {
#if SEND_PYTHON
    Serial.printf("$NOPOS,%d\n", use);
#endif
#if SHOW_POSITION
    Serial.printf("POS: need %d anchors, heard %d%s\n", MIN_BEACONS, use,
                  ekf.init ? "  [holding last position]" : "");
#endif
    return;
  }

  float cx, cy;
  centroid(cand, use, cx, cy);
  if (!cenInit) { cenX = cx; cenY = cy; cenInit = true; }
  else { cenX += CEN_ALPHA * (cx - cenX); cenY += CEN_ALPHA * (cy - cenY); }

  float tx = cx, ty = cy, rms = 0;
  bool ok = trilaterate(cand, use, tx, ty, rms);
  const char* status = "ok";
  if (!ok) { tx = cx; ty = cy; status = "degenerate geometry, using centroid"; }
  else if (rms > RMS_WARN) status = "distances disagree, check N / calibration";

  // ---- position filter: WiFi measurement -> EKF ----
  // Steps are applied in compassPoll() as they happen, so the estimate keeps
  // moving between fixes; this only corrects it.
  float zx = tx, zy = ty;
#if POS_SOURCE_CENTROID
  zx = cx; zy = cy;            // follow the weighted centroid instead
#endif
  float var = fminf(fmaxf(rms * rms, EKF_R_MIN), EKF_R_MAX);
  pushFix(zx, zy);
  ekfUpdate(zx, zy, var);

  float ox = ekf.x, oy = ekf.y;
  clampPos(ox, oy);

#if SEND_PYTHON
  Serial.printf("$POS,%lu,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%d,%d\n",
                (unsigned long)now, ox, oy, tx, ty, cenX, cenY, rms, use, (int)cand[0].id);
  // The raw centroid, before the EKF and before the CEN_ALPHA smoothing, so the
  // viewer can show what WiFi alone would say. cenX,cenY above are the smoothed one.
  Serial.printf("$CEN,%lu,%.2f,%.2f\n", (unsigned long)now, cx, cy);
#endif
#if SHOW_POSITION
  Serial.printf("TRI (%.1f, %.1f)  raw (%.1f, %.1f) | CEN (%.1f, %.1f) | rms %.2f m | %d anchors | %s\n",
                ox, oy, tx, ty, cenX, cenY, rms, use, status);
#endif
  (void)status;
}
