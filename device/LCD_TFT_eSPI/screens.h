// Wayfindr screens, drawn into the full-screen sprite `fb` (320x240, landscape).
// Positions, sizes, colours and text baselines come from design/wayfindr-screens-320x240.figcraft.
// The same file builds on the PC for previews (device/tools/preview).
#pragma once
#include <TFT_eSPI.h>
#include "atkinson_fonts.h"
#include "icons.h"

extern TFT_eSprite fb;

// Colours from DEVICE-SPEC.md section 4, as RGB565
constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) { return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3); }
const uint16_t C_WHITE = rgb(0xF5, 0xF5, 0xF0), C_GREY = rgb(0xC2, 0xC2, 0xBB), C_DARK = rgb(0x2C, 0x2C, 0x2A);
const uint16_t C_BLACK = 0, C_RADAR_BG = rgb(0x0B, 0x0B, 0x0B), C_RADAR_RING = rgb(0x3A, 0x3A, 0x37);

struct Trip {         // what every trip screen shows in its top bar and progress bar
  const char *dest;   // "Menuju <dest>"
  int checkpoints;    // progress bar segments
  int done;           // segments already full
  float fill;         // how far the current segment is filled, 0..1
};

struct Place {              // a place on the Eksplorasi radar
  const char *name;
  int clock;                // direction as a clock position, 12 = straight ahead
  int metres;
  const uint8_t *icon;      // shown in a white disc on the radar; nullptr = plain marker
};

// ---- building blocks ----

// Draws text with its left end (or centre, datum C_BASELINE) on the baseline y; returns its width.
int text(const uint8_t *font, uint16_t colour, const char *s, int x, int y, uint8_t datum = L_BASELINE) {
  fb.loadFont(font);
  fb.setTextColor(colour, C_BLACK);  // smooth-font edges blend toward black, the screen background
  fb.setTextDatum(datum);
  return fb.drawString(s, x, y);
}

void topBar(const Trip &t) {
  int x = 12 + text(atkinson_reg_20, C_GREY, "Menuju", 12, 28) + 7;
  text(atkinson_bold_20, C_WHITE, t.dest, x, 28);
}

void progressBar(const Trip &t) {  // one 6 px pill per checkpoint, 4 px gaps, across 296 px
  int w = (296 - 4 * (t.checkpoints - 1)) / t.checkpoints;
  for (int i = 0; i < t.checkpoints; i++) {
    int x = 12 + i * (w + 4);
    fb.fillSmoothRoundRect(x, 222, w, 6, 3, i < t.done ? C_WHITE : C_DARK, C_BLACK);
    if (i == t.done && t.fill > 0) fb.fillSmoothRoundRect(x, 222, max(6, (int)(w * t.fill)), 6, 3, C_WHITE, C_BLACK);
  }
}

void edgeTab(bool right, int y) { fb.fillSmoothRoundRect(right ? 316 : 0, y, 4, 44, 2, C_WHITE, C_BLACK); }

// Side-button hint: a 6x22 pill, then the hint text 15 px to the right.
void buttonHint(const char *s, int x, int y, uint16_t colour) {
  fb.fillSmoothRoundRect(x, y - 17, 6, 22, 3, C_WHITE, C_BLACK);
  text(atkinson_reg_18, colour, s, x + 15, y);
}

// Icon from icons.h (width, height, alpha bytes), blended in `colour` over what is already drawn.
void drawIcon(const uint8_t *icon, int x, int y, uint16_t colour) {
  int w = pgm_read_byte(icon), h = pgm_read_byte(icon + 1);
  for (int j = 0; j < h; j++)
    for (int i = 0; i < w; i++) {
      uint8_t a = pgm_read_byte(icon + 2 + j * w + i);
      if (a) fb.drawPixel(x + i, y + j, fb.alphaBlend(a, colour, fb.readPixel(x + i, y + j)));
    }
}

// Navigation arrow drawn as triangles, so it stays sharp at any angle (a rotated bitmap goes jagged).
// deg: 0 = straight ahead (up), clockwise. Shape from the Navigasi screen: 93x98 px at size 49.
void drawArrow(int cx, int cy, int size, float deg, uint16_t c) {
  static const float P[7][2] = {{0, -1}, {-0.952f, 0}, {0.952f, 0},                          // head
                                {-0.333f, 0}, {0.333f, 0}, {0.333f, 1}, {-0.333f, 1}};  // shaft
  float s = sinf(deg * DEG_TO_RAD) * size, co = cosf(deg * DEG_TO_RAD) * size;
  int x[7], y[7];
  for (int i = 0; i < 7; i++) {
    x[i] = cx + lroundf(P[i][0] * co - P[i][1] * s);
    y[i] = cy + lroundf(P[i][0] * s + P[i][1] * co);
  }
  fb.fillTriangle(x[0], y[0], x[1], y[1], x[2], y[2], c);
  fb.fillTriangle(x[3], y[3], x[4], y[4], x[5], y[5], c);
  fb.fillTriangle(x[3], y[3], x[5], y[5], x[6], y[6], c);
}

void glyphCheck(float x, float y) {  // 30x21 tick, 5.7 px stroke, round ends
  fb.drawWideLine(x, y + 11.3f, x + 9.7f, y + 20.8f, 5.7f, C_WHITE, C_BLACK);
  fb.drawWideLine(x + 9.7f, y + 20.8f, x + 30, y, 5.7f, C_WHITE, C_BLACK);
}

void glyphWarning(int x, int y) {  // 37x33 triangle with a cut-out "!"
  fb.fillTriangle(x + 18, y, x + 37, y + 33, x, y + 33, C_WHITE);
  fb.fillRect(x + 16, y + 12, 5, 11, C_BLACK);
  fb.fillRect(x + 16, y + 26, 5, 4, C_BLACK);
}

void glyphFlag(int x, int y) {  // 28x35 flag on a pole
  fb.fillRect(x, y, 4, 35, C_WHITE);
  fb.fillRect(x + 7, y + 2, 16, 17, C_WHITE);
  fb.fillTriangle(x + 22, y + 2, x + 28, y + 2, x + 22, y + 10, C_WHITE);
  fb.fillTriangle(x + 22, y + 10, x + 28, y + 19, x + 22, y + 19, C_WHITE);
}

// Blends `alpha(dx)` white over the pixels of a wedge of the radar (angles clockwise from up, degrees).
template <typename F>
void blendWedge(int cx, int cy, float r, float a0, float a1, F alpha) {
  for (int y = cy - r; y <= cy; y++)
    for (int x = cx - r; x <= cx + r; x++) {
      float dx = x - cx, dy = y - cy, ang = atan2f(dx, -dy) / DEG_TO_RAD;
      if (dx * dx + dy * dy > r * r || ang < a0 || ang > a1) continue;
      fb.drawPixel(x, y, fb.alphaBlend(alpha(dx), C_WHITE, fb.readPixel(x, y)));
    }
}

// Eksplorasi radar: 51 px radius = 60 m, you in the middle facing up, destination as a diamond.
void radar(int cx, int cy, const Place *places, int count, float destDeg, int destMetres) {
  const float R = 51.2f, PX_PER_M = R / 60;
  fb.fillSmoothCircle(cx, cy, 51, C_RADAR_BG, C_BLACK);
  fb.drawSmoothCircle(cx, cy, 34, C_RADAR_RING, C_RADAR_BG);
  fb.drawSmoothCircle(cx, cy, 17, C_RADAR_RING, C_RADAR_BG);
  blendWedge(cx, cy, R, -24.1f, 24.1f, [](float) { return (uint8_t)26; });  // facing cone, 10 % white
  blendWedge(cx, cy, R, 0, 40.1f, [](float dx) { return (uint8_t)(41 * dx / 33); });  // sweep, 0..16 % white
  fb.drawSmoothArc(cx, cy, 52, 51, 0, 360, C_WHITE, C_BLACK);

  auto at = [&](int deg, int metres, float &x, float &y) {
    x = cx + sinf(deg * DEG_TO_RAD) * metres * PX_PER_M;
    y = cy - cosf(deg * DEG_TO_RAD) * metres * PX_PER_M;
  };
  float x, y;
  at(destDeg, destMetres, x, y);  // destination diamond: white outline, black inside
  fb.fillTriangle(x, y - 7, x + 7, y, x - 7, y, C_WHITE);
  fb.fillTriangle(x, y + 7, x + 7, y, x - 7, y, C_WHITE);
  fb.fillTriangle(x, y - 5, x + 5, y, x - 5, y, C_BLACK);
  fb.fillTriangle(x, y + 5, x + 5, y, x - 5, y, C_BLACK);

  for (int i = 0; i < count; i++) {
    if (places[i].icon) continue;
    at(places[i].clock * 30, places[i].metres, x, y);
    fb.fillSmoothCircle(x, y, 5, C_WHITE);
    fb.fillSmoothCircle(x, y, 3, C_BLACK);
  }
  for (int i = 0; i < count; i++) {  // places with an icon: dashed line from you, white disc, icon
    if (!places[i].icon) continue;
    at(places[i].clock * 30, places[i].metres, x, y);
    float len = places[i].metres * PX_PER_M, ux = (x - cx) / len, uy = (y - cy) / len;
    for (float d = 0; d < len; d += 4.8f)
      fb.drawWideLine(cx + ux * d, cy + uy * d, cx + ux * min(d + 2.4f, len), cy + uy * min(d + 2.4f, len), 1.2f, C_WHITE);
    fb.fillSmoothCircle(x, y, 12, C_WHITE);
    drawIcon(places[i].icon, lroundf(x) - 6, lroundf(y) - 7, C_BLACK);
  }
  // you: arrow pointer facing up
  fb.fillTriangle(cx, cy - 7, cx + 6, cy + 5, cx, cy + 2, C_WHITE);
  fb.fillTriangle(cx, cy - 7, cx - 6, cy + 5, cx, cy + 2, C_WHITE);
}

// ---- screens (DEVICE-SPEC.md section 4) ----

void screenHome() {
  fb.loadFont(atkinson_xbold_60);
  int w = fb.textWidth("wayfindr"), x = 160 - (w + 3 + 18) / 2;  // wordmark + 18 px dot, centred together
  text(atkinson_xbold_60, C_WHITE, "wayfindr", x, 101);
  fb.fillSmoothCircle(x + w + 3 + 9, 98, 9, C_WHITE, C_BLACK);
  text(atkinson_bold_22, C_WHITE, "Menunggu trip dari ponsel", 160, 146, C_BASELINE);
  text(atkinson_reg_18, C_GREY, "Buka aplikasi Wayfindr", 160, 185, C_BASELINE);
}

// deg: arrow direction, 0 = straight ahead, clockwise. The 74 px font has digits only.
void screenNavigasi(const Trip &t, int metres, const char *line1, const char *line2, float deg) {
  topBar(t);
  drawArrow(68, 128, 49, deg, C_WHITE);
  fb.loadFont(atkinson_bold_74);
  fb.setTextColor(C_WHITE, C_BLACK);
  fb.setTextDatum(L_BASELINE);
  int x = 144 + fb.drawNumber(metres, 144, 122) + 6;
  text(atkinson_bold_26, C_WHITE, "m", x, 122);
  text(atkinson_bold_22, C_WHITE, line1, 144, 160);
  text(atkinson_bold_22, C_WHITE, line2, 144, 185);
  progressBar(t);
}

void screenPause(const Trip &t) {
  topBar(t);
  fb.fillSmoothRoundRect(30, 94, 21, 67, 5, C_WHITE, C_BLACK);  // pause bars
  fb.fillSmoothRoundRect(58, 94, 21, 67, 5, C_WHITE, C_BLACK);
  text(atkinson_bold_18, C_GREY, "Pause", 116, 84);
  text(atkinson_bold_27, C_WHITE, "Lihat sekitar?", 116, 118);
  buttonHint("Eksplorasi", 116, 153, C_WHITE);
  text(atkinson_reg_18, C_GREY, "Jalan untuk lanjut", 116, 184);
  edgeTab(false, 70);
  progressBar(t);
}

// places: the first 3 are listed on the right; all are shown on the radar.
void screenEksplorasi(const Trip &t, const Place *places, int count, float destDeg, int destMetres) {
  topBar(t);
  radar(68, 128, places, count, destDeg, destMetres);
  for (int i = 0; i < min(count, 3); i++) {
    char line[32];
    snprintf(line, sizeof line, "jam %d · %d m", places[i].clock, places[i].metres);
    text(atkinson_bold_18, C_WHITE, places[i].name, 138, 63 + 45 * i);
    text(atkinson_reg_15, C_GREY, line, 138, 82 + 45 * i);
  }
  buttonHint("Kembali ke rute", 138, 203, C_GREY);
  edgeTab(false, 70);
  progressBar(t);
}

// Arrived at checkpoint `reached` (1-based); the top bar already names the next one.
void screenSampai(const Trip &t, const char *reached) {
  char label[40];
  snprintf(label, sizeof label, "Sudah sampai · %d dari %d", t.done, t.checkpoints);
  topBar(t);
  glyphCheck(17, 92.5f);
  text(atkinson_reg_20, C_GREY, label, 64, 109);
  text(atkinson_bold_40, C_WHITE, reached, 12, 165);
  progressBar(t);
}

// Tolong 1: help button held; ring fills over the hold time.
void screenTolongHold(const Trip &t, float progress, const char *secondsLeft) {
  topBar(t);
  fb.drawSmoothArc(64, 128, 48, 39, 0, 360, C_DARK, C_BLACK);
  // TFT_eSPI arc angles: 0 = 6 o'clock, so 12 o'clock is 180
  if (progress >= 1) fb.drawSmoothArc(64, 128, 48, 39, 0, 360, C_WHITE, C_BLACK);
  else if (progress > 0) fb.drawSmoothArc(64, 128, 48, 39, 180, (180 + (int)(360 * progress)) % 360, C_WHITE, C_BLACK, true);
  text(atkinson_bold_30, C_WHITE, secondsLeft, 65, 139, C_BASELINE);
  text(atkinson_bold_27, C_WHITE, "Terus tahan", 136, 123);
  text(atkinson_reg_18, C_GREY, "Lepas untuk batal", 136, 157);
  edgeTab(true, 120);
  progressBar(t);
}

// Tolong 2-4 share one layout: glyph + grey label, big title, grey hint.
enum Glyph { GLYPH_WARNING, GLYPH_CHECK };
void screenTolong(const Trip &t, Glyph g, const char *label, const char *title, const char *hint) {
  topBar(t);
  if (g == GLYPH_WARNING) glyphWarning(14, 76);
  else glyphCheck(17, 83.5f);
  text(atkinson_reg_20, C_GREY, label, 64, 100);
  text(atkinson_bold_28, C_WHITE, title, 12, 146);
  text(atkinson_reg_18, C_GREY, hint, 12, 176);
  progressBar(t);
}

void screenSelesai(int checkpoints, int minutes) {
  char v[12];
  glyphFlag(19, 68);
  text(atkinson_reg_20, C_GREY, "Perjalanan selesai", 64, 92);
  text(atkinson_bold_36, C_WHITE, "Selamat jalan!", 12, 144);
  snprintf(v, sizeof v, "%d/%d", checkpoints, checkpoints);
  int x = 12 + text(atkinson_bold_30, C_WHITE, v, 12, 184) + 6;
  x += text(atkinson_reg_18, C_GREY, "checkpoint", x, 184) + 24;
  snprintf(v, sizeof v, "%d", minutes);
  x += text(atkinson_bold_30, C_WHITE, v, x, 184) + 6;
  text(atkinson_reg_18, C_GREY, "menit", x, 184);
  progressBar({"", checkpoints, checkpoints, 0});
}
