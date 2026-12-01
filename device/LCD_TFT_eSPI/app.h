// Wayfindr screen rules: the device state, and which screen shows when (DEVICE-SPEC.md sections 3, 4, 7).
// Changes only through the app* event functions and appTick. Time is passed in (ms), so it also runs on the PC.
// Whatever feeds the events (sim.h now, the phone link later) never picks a screen itself.
#pragma once
#include "screens.h"
#include <string.h>
#ifndef APP_LOG
#define APP_LOG(...) Serial.printf(__VA_ARGS__)
#endif

enum Screen { S_HOME, S_NAV, S_PAUSE, S_EXPLORE, S_SAMPAI, S_HELP_HOLD, S_HELP_SENT, S_HELP_COMING, S_HELP_ARRIVED, S_SELESAI };
static const char *const SCREEN_NAMES[] = {"Home", "Navigasi", "Pause", "Eksplorasi", "Sudah sampai", "Tolong 1 hold",
                                           "Tolong 2 sent", "Tolong 3 coming", "Tolong 4 arrived", "Selesai"};
enum HelpUpdate { HELP_COMING, HELP_ARRIVED, HELP_CANCELLED };

const uint32_t STILL_MS = 2000, HOLD_MS = 2000, SAMPAI_MS = 3000, SELESAI_MS = 6000, ARRIVED_MS = 4000, TURN_ANIM_MS = 600;

struct App {
  Screen screen = S_HOME, back = S_NAV, holdBack = S_NAV;  // where Eksplorasi / a short Tolong hold return to
  const char *const *names = nullptr;
  int count = 0, done = 0;
  int metres = 0;
  float fill = 0, arrowDeg = 0;
  char line1[32] = "", line2[32] = "", helper[40] = "", eta[24] = "";
  const Place *places = nullptr;
  int placeCount = 0;
  uint32_t since = 0, tripStart = 0, holdStart = 0, stillSince = 0;
  bool still = false, dirty = true;
  float arrowFrom = 0;
  uint32_t arrowSince = 0;
};

inline void vib(const char *event) { APP_LOG("VIB %s\n", event); }  // shortcut: no motor yet, log only

float easeOutBack(float t) { const float c = 1.70158f; t -= 1; return 1 + (c + 1) * t * t * t + c * t * t; }

static void go(App &a, Screen s, uint32_t now) {
  a.screen = s;
  a.since = now;
  a.dirty = true;
  if (s == S_NAV && a.still) a.stillSince = now;  // the 2 s before Pause count from when the route shows again
  APP_LOG("SCREEN %s\n", SCREEN_NAMES[s]);
}

static bool onTrip(const App &a) { return a.screen != S_HOME && a.screen != S_SELESAI; }
static bool onHelp(const App &a) { return a.screen >= S_HELP_SENT && a.screen <= S_HELP_ARRIVED; }

// Arrow angle as drawn: turns from arrowFrom to arrowDeg the short way, with a small overshoot.
float appArrowShown(const App &a, uint32_t now) {
  float k = (now - a.arrowSince) / (float)TURN_ANIM_MS;
  if (k >= 1) return a.arrowDeg;
  float d = fmodf(a.arrowDeg - a.arrowFrom + 540, 360) - 180;
  return a.arrowFrom + d * easeOutBack(k);
}

void appTripReceived(App &a, const char *const *names, int count, uint32_t now) {
  a.names = names;
  a.count = count;
  a.done = 0;
  a.tripStart = now;
  a.still = false;
  a.helper[0] = a.eta[0] = 0;
  a.arrowDeg = a.arrowFrom = 0;
  vib("new route");
  go(a, S_NAV, now);
}

void appNav(App &a, int metres, float fill, float arrowDeg, const char *line1, const char *line2, uint32_t now) {
  if (metres != a.metres || (int)(fill * 100) != (int)(a.fill * 100) || strcmp(line1, a.line1) || strcmp(line2, a.line2)) a.dirty = true;
  if (arrowDeg != a.arrowDeg) {
    a.arrowFrom = appArrowShown(a, now);
    a.arrowSince = now;
    a.arrowDeg = arrowDeg;
    a.dirty = true;
  }
  a.metres = metres;
  a.fill = fill;
  strncpy(a.line1, line1, sizeof a.line1 - 1);
  strncpy(a.line2, line2, sizeof a.line2 - 1);
}

void appStill(App &a, bool still, uint32_t now) {
  if (still && !a.still) a.stillSince = now;
  a.still = still;
  if (!still && a.screen == S_PAUSE) go(a, S_NAV, now);
}

void appCheckpoint(App &a, uint32_t now) {
  if (!onTrip(a) || a.done >= a.count) return;
  a.done++;
  a.fill = 0;
  vib("arrived");
  go(a, a.done == a.count ? S_SELESAI : S_SAMPAI, now);
}

void appExplore(App &a, uint32_t now) {
  if (a.screen == S_NAV || a.screen == S_PAUSE) {
    a.back = a.screen;
    go(a, S_EXPLORE, now);
  } else if (a.screen == S_EXPLORE) {
    go(a, a.back, now);
  } else {
    return;
  }
  vib("tap");
}

void appHelpHold(App &a, bool held, uint32_t now) {
  if (held && (a.screen == S_NAV || a.screen == S_PAUSE || a.screen == S_EXPLORE || a.screen == S_SAMPAI)) {
    a.holdBack = a.screen;
    a.holdStart = now;
    go(a, S_HELP_HOLD, now);
  } else if (!held && a.screen == S_HELP_HOLD) {
    APP_LOG("help: let go early, nothing sent\n");
    go(a, a.holdBack, now);
  }
}

void appHelpUpdate(App &a, HelpUpdate u, const char *helper, const char *eta, uint32_t now) {
  if (u == HELP_COMING && (a.screen == S_HELP_SENT || a.screen == S_HELP_COMING)) {
    strncpy(a.helper, helper, sizeof a.helper - 1);
    strncpy(a.eta, eta, sizeof a.eta - 1);
    go(a, S_HELP_COMING, now);
  } else if (u == HELP_ARRIVED && (a.screen == S_HELP_SENT || a.screen == S_HELP_COMING)) {
    vib("tap");
    go(a, S_HELP_ARRIVED, now);
  } else if (u == HELP_CANCELLED && onHelp(a)) {
    APP_LOG("help: cancelled\n");
    go(a, S_NAV, now);
  }
}

void appTick(App &a, uint32_t now) {
  uint32_t t = now - a.since;
  switch (a.screen) {
    case S_NAV:
      if (a.still && now - a.stillSince >= STILL_MS) { vib("pause"); go(a, S_PAUSE, now); }
      break;
    case S_HELP_HOLD:
      if (now - a.holdStart >= HOLD_MS) { vib("help sent"); APP_LOG("help: request sent\n"); go(a, S_HELP_SENT, now); }
      break;
    case S_SAMPAI: if (t >= SAMPAI_MS) go(a, S_NAV, now); break;
    case S_SELESAI: if (t >= SELESAI_MS) go(a, S_HOME, now); break;
    case S_HELP_ARRIVED: if (t >= ARRIVED_MS) go(a, S_NAV, now); break;
    default: break;
  }
}

bool appWalking(const App &a) { return a.screen == S_NAV || a.screen == S_PAUSE; }

bool appAnimating(const App &a, uint32_t now) {
  return a.screen == S_HELP_HOLD || (a.screen == S_NAV && now - a.arrowSince < TURN_ANIM_MS && a.arrowFrom != a.arrowDeg);
}

void appDraw(App &a, uint32_t now) {
  fb.fillSprite(C_BLACK);
  Trip t = {a.count ? a.names[min(a.done, a.count - 1)] : "", a.count, a.done, a.fill};
  char buf[40];
  switch (a.screen) {
    case S_HOME: screenHome(); break;
    case S_NAV: screenNavigasi(t, a.metres, a.line1, a.line2, appArrowShown(a, now)); break;
    case S_PAUSE: screenPause(t); break;
    case S_EXPLORE: screenEksplorasi(t, a.places, a.placeCount, a.arrowDeg, a.metres); break;
    case S_SAMPAI: screenSampai(t, a.names[a.done - 1]); break;
    case S_HELP_HOLD: {
      float held = min(1.0f, (now - a.holdStart) / (float)HOLD_MS);
      snprintf(buf, sizeof buf, "%.1f", HOLD_MS / 1000.0f * (1 - held));
      screenTolongHold(t, held, buf);
      break;
    }
    case S_HELP_SENT: screenTolong(t, GLYPH_WARNING, "Bantuan terkirim", "Petugas menuju Anda", "Batalkan lewat ponsel"); break;
    case S_HELP_COMING: screenTolong(t, GLYPH_WARNING, a.eta, a.helper, "Batalkan lewat ponsel"); break;
    case S_HELP_ARRIVED: {
      const char *who = a.helper[0] ? a.helper : "Petugas";  // first part of "Rina, Layanan Khusus"
      snprintf(buf, sizeof buf, "%.*s di samping Anda", (int)strcspn(who, ","), who);
      screenTolong(t, GLYPH_CHECK, "Bantuan tiba", buf, "Rute lanjut otomatis");
      break;
    }
    case S_SELESAI: screenSelesai(a.count, max(1, (int)((a.since - a.tripStart + 30000) / 60000))); break;
  }
  a.dirty = false;
}
