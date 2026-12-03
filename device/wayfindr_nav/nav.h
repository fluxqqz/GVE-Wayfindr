// Guidance: walks the trip's checkpoints using the fused position and compass from pos.h, and only calls app.h
// events (appNav, appStill, appCheckpoint), the same ones sim.h uses for the fake trip.
// The checkpoint names the phone sends are looked up in NAV_POINTS: case, spaces and punctuation are ignored, so
// "Check-in" finds "Check In" and "gate1" finds "Gate 1". The route is a straight line to each checkpoint in turn.
#pragma once
#include <ctype.h>
#include "app.h"
#include "pos.h"

// ---------------- map: EDIT checkpoint positions (map metres) and arrival radius (m) ----------------
// Loose radius for a point you only pass, tight for the destination.
struct NavPoint { const char *name; float x, y, arrive; };
const NavPoint NAV_POINTS[] = {
  {"Check In", 0.5f, 1.5f, 1.5f},
  {"Luggage", 0.5f, 5.0f, 1.5f},
  {"Gate 1", 2.5f, 4.0f, 0.8f},
};
const int NAV_POINT_N = sizeof(NAV_POINTS) / sizeof(NAV_POINTS[0]);

const int NAV_MAX_CP = 20;                // same limit as link.h
const uint32_t NAV_ARRIVE_HOLD_MS = 1000; // inside the radius this long, so one noisy fix cannot skip a checkpoint
const float NAV_HYST_DEG = 8;             // the arrow turns only this far past a 45 deg sector's edge
const float NAV_NEAR_FACTOR = 2;          // "hampir sampai" inside this many arrival radii

static struct {
  const NavPoint *pts[NAV_MAX_CP];
  int n, leg;
  float legStart, arrow;                  // legStart < 0: not measured yet for this leg
  bool active, arrowSet, inside;
  uint32_t insideSince;
} nav;

static bool navSameName(const char *a, const char *b) {
  for (;;) {
    while (*a && !isalnum((unsigned char)*a)) a++;
    while (*b && !isalnum((unsigned char)*b)) b++;
    if (!*a || !*b) return !*a && !*b;
    if (tolower((unsigned char)*a++) != tolower((unsigned char)*b++)) return false;
  }
}

// Index in NAV_POINTS, or -1.
int navFind(const char *name) {
  for (int i = 0; i < NAV_POINT_N; i++)
    if (navSameName(name, NAV_POINTS[i].name)) return i;
  return -1;
}

static float navWrap(float a) {
  while (a > 180.0f) a -= 360.0f;
  while (a <= -180.0f) a += 360.0f;
  return a;
}

// Compass bearing (0 = north, clockwise) from (x, y) to p. Map +Y is MAP_Y_BEARING and bearings grow clockwise,
// so the angle from +Y is atan2(dx, dy).
static float navBearingTo(float x, float y, const NavPoint &p) {
  return navWrap(MAP_Y_BEARING + atan2f(p.x - x, p.y - y) * 57.29578f);
}

// err (+ = target to the right) -> one of 8 arrow directions, 0 = straight, clockwise, 180 = turn around.
// Changes only once err is NAV_HYST_DEG past the current sector's edge, so the arrow does not flicker.
static float navArrow(float err) {
  float q = roundf(err / 45) * 45;
  if (q <= -180) q = 180;
  if (!nav.arrowSet || fabsf(navWrap(err - nav.arrow)) > 22.5f + NAV_HYST_DEG) { nav.arrow = q; nav.arrowSet = true; }
  return nav.arrow;
}

static const char *navInstruction(int arrow) {
  switch (arrow) {
    case 0: return "Lurus";
    case 45: return "Serong kanan";
    case -45: return "Serong kiri";
    case 90: return "Belok kanan";
    case -90: return "Belok kiri";
    case 135: return "Putar kanan";
    case -135: return "Putar kiri";
    default: return "Putar balik";
  }
}

// Starts a trip through the named checkpoints. Returns false (and changes nothing) if a name is not on the map.
// names must outlive the trip (app.h keeps the pointers).
bool navTrip(App &a, const char *const *names, int count, uint32_t now) {
  if (count < 1 || count > NAV_MAX_CP) return false;
  int idx[NAV_MAX_CP];
  for (int i = 0; i < count; i++)
    if ((idx[i] = navFind(names[i])) < 0) { APP_LOG("nav: checkpoint \"%s\" is not on the map (NAV_POINTS)\n", names[i]); return false; }
  for (int i = 0; i < count; i++) nav.pts[i] = &NAV_POINTS[idx[i]];
  nav.n = count;
  nav.leg = 0;
  nav.legStart = -1;
  nav.arrowSet = nav.inside = false;
  nav.active = true;
  appTripReceived(a, names, count, now);
  return true;
}

bool navActive() { return nav.active; }
void navStop() { nav.active = false; }

static void navNext(App &a, uint32_t now) {
  nav.leg++;
  nav.legStart = -1;
  nav.arrowSet = nav.inside = false;
  if (nav.leg >= nav.n) nav.active = false;
  appCheckpoint(a, now);
}

// 'n' on Serial: count the current checkpoint as reached.
void navSkip(App &a, uint32_t now) {
  if (nav.active && appWalking(a)) navNext(a, now);
}

// Call every loop(). fix: the position is valid. compass: 0..360, 0 = north, clockwise. walking: a recent step.
void navStep(App &a, bool fix, float x, float y, float compass, bool walking, uint32_t now) {
  if (!nav.active) return;
  if (!onTrip(a)) { nav.active = false; return; }  // trip restarted or finished elsewhere
  if (!fix) { appNav(a, 0, 0, 0, "Mencari posisi", "tunggu sebentar", now); return; }

  const NavPoint &p = *nav.pts[nav.leg];
  float dist = hypotf(p.x - x, p.y - y);
  if (nav.legStart < 0) nav.legStart = fmaxf(dist, 0.1f);
  float before = nav.arrowSet ? nav.arrow : 0;
  int arrow = (int)navArrow(navWrap(navBearingTo(x, y, p) - compass));
  if (arrow != before && arrow != 0 && a.screen == S_NAV) vib(arrow == 180 ? "U-turn" : arrow < 0 ? "left turn" : "right turn");
  float fill = fminf(fmaxf(1 - dist / nav.legStart, 0), 1);
  appNav(a, (int)ceilf(dist), fill, arrow, navInstruction(arrow), dist <= p.arrive * NAV_NEAR_FACTOR ? "hampir sampai" : "", now);

  if (!appWalking(a)) return;  // help, Eksplorasi or Sudah sampai on screen: no pause and no arrival
  appStill(a, !walking, now);
  if (dist > p.arrive) { nav.inside = false; return; }
  if (!nav.inside) { nav.inside = true; nav.insideSince = now; }
  if (now - nav.insideSince >= NAV_ARRIVE_HOLD_MS) navNext(a, now);
}
