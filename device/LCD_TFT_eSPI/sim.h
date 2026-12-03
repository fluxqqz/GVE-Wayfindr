// Fake walking for testing the screen flow without positioning: walks whatever trip it is given (from the phone, or
// the 5-checkpoint demo trip) at 1.4 m/s, with one scripted stop, and fakes staff updates after a help request.
// It only calls app.h events. Positioning replaces this file later.
#pragma once
#include "app.h"

struct Seg { float m; int turn; };  // straight stretch, then turn: -90 left, 90 right, 0 = checkpoint
struct Leg { const Seg *segs; int n; };

static const char *const SIM_NAMES[] = {"Drop Bagasi", "Check-in", "Imigrasi", "Keamanan", "Gate 1"};
static const Seg SIM_L0[] = {{30, -90}, {25, 0}};
static const Seg SIM_L1[] = {{40, 90}, {30, -90}, {20, 0}};
static const Seg SIM_L2[] = {{35, 90}, {25, 0}};
static const Seg SIM_L3[] = {{25, -90}, {40, 0}};
static const Seg SIM_L4[] = {{45, 90}, {20, -90}, {30, 0}};
static const Leg SIM_LEGS[] = {{SIM_L0, 2}, {SIM_L1, 3}, {SIM_L2, 2}, {SIM_L3, 2}, {SIM_L4, 3}};
static const Place SIM_PLACES[] = {{"Toilet", 2, 25, icon_toilet}, {"Area Duduk", 11, 25, nullptr},
                                   {"Titik Kumpul", 4, 40, nullptr}, {"Kursi Tunggu", 8, 54, nullptr}};
const float SIM_SPEED = 1.4f;              // m/s
const int SIM_STOP_LEG = 1;                // scripted stop halfway through this leg
const uint32_t SIM_STOP_MS = 6000, SIM_HOME_MS = 3000, SIM_COMING_MS = 3000, SIM_ARRIVE_MS = 6000;
const float TURN_SHOW_M = 12, TURN_VIB_M = 1.5f;

static struct {
  int leg, vibSeg;
  float walked;                            // metres into the current leg
  uint32_t last, stopUntil;
  bool stopped, stopDone, demo;           // demo: Home starts the demo trip by itself, and again after each one
} sim;

static const Leg &simLeg(int leg) { return SIM_LEGS[leg % 5]; }  // shortcut: trips longer than 5 reuse the demo legs, until positioning

static float legLength(int leg) {
  float m = 0;
  for (int i = 0; i < simLeg(leg).n; i++) m += simLeg(leg).segs[i].m;
  return m;
}

void simStart(App &a, uint32_t now, bool demo) {
  a = App();
  a.places = SIM_PLACES;
  a.placeCount = 4;
  a.since = now;
  sim = {};
  sim.last = now;
  sim.vibSeg = -1;
  sim.demo = demo;
  if (demo) APP_LOG("SCREEN Home (demo trip arrives in %lu s)\n", (unsigned long)(SIM_HOME_MS / 1000));
  else APP_LOG("SCREEN Home (waiting for a trip from the phone)\n");
}

void simSkip(App &a, uint32_t now) {
  if (appWalking(a) && sim.leg < a.count) { sim.walked = legLength(sim.leg); sim.stopDone = true; }  // no stop on a skipped leg
}

void simToggleStop(App &a, uint32_t now) {
  sim.stopped = !sim.stopped;
  APP_LOG("sim: %s\n", sim.stopped ? "standing still" : "walking");
}

// Sends the Navigasi values for where we are in the current leg.
static void simNav(App &a, uint32_t now) {
  float len = legLength(sim.leg);
  // where in the leg: the segment we're on and the metres to its end
  const Leg &L = simLeg(sim.leg);
  float end = 0;
  int i = 0;
  for (; i < L.n; i++) { end += L.segs[i].m; if (sim.walked < end) break; }
  const Seg &s = L.segs[i];
  float toEnd = end - sim.walked;
  int toEndM = (int)ceilf(toEnd);
  const char *side = s.turn < 0 ? "kiri" : "kanan";
  char l1[32], l2[32];
  float arrow = 0;
  if (s.turn && toEnd <= TURN_SHOW_M) {    // turn shown 12 m before
    arrow = s.turn;
    snprintf(l1, sizeof l1, "Belok %s", side);
    snprintf(l2, sizeof l2, "dalam %d m", toEndM);
    if (toEnd <= TURN_VIB_M && sim.vibSeg != sim.leg * 10 + i) {
      sim.vibSeg = sim.leg * 10 + i;
      vib(s.turn < 0 ? "left turn" : "right turn");
    }
  } else {
    snprintf(l1, sizeof l1, "Lurus %d m,", toEndM);
    if (s.turn) snprintf(l2, sizeof l2, "lalu belok %s", side);
    else snprintf(l2, sizeof l2, "lalu sampai");
  }
  appNav(a, (int)ceilf(len - sim.walked), sim.walked / len, arrow, l1, l2, now);
}

static void simWalk(App &a, const char *const *names, int count, uint32_t now) {
  sim.leg = 0; sim.walked = 0; sim.vibSeg = -1; sim.stopDone = false; sim.stopUntil = 0;
  appTripReceived(a, names, count, now);
  simNav(a, now);  // values ready before the first Navigasi frame
}

// A trip from the phone: walk it once, then wait on Home for the next one. names must outlive the trip.
void simTrip(App &a, const char *const *names, int count, uint32_t now) {
  sim.demo = false;
  simWalk(a, names, count, now);
}

void simStep(App &a, uint32_t now) {
  uint32_t dt = now - sim.last;
  sim.last = now;
  uint32_t onScreen = now - a.since;

  if (a.screen == S_HOME) {
    if (sim.demo && onScreen >= SIM_HOME_MS) simWalk(a, SIM_NAMES, 5, now);
    return;
  }
  // fake staff answering a help request
  if (a.screen == S_HELP_SENT && onScreen >= SIM_COMING_MS) appHelpUpdate(a, HELP_COMING, "Rina, Layanan Khusus", "± 1 menit lagi", now);
  if (a.screen == S_HELP_COMING && onScreen >= SIM_ARRIVE_MS) appHelpUpdate(a, HELP_ARRIVED, "", "", now);
  if (!appWalking(a) || sim.leg >= a.count) return;

  float len = legLength(sim.leg);
  if (sim.leg == SIM_STOP_LEG && !sim.stopDone && sim.walked >= len / 2) { sim.stopDone = true; sim.stopUntil = now + SIM_STOP_MS; }
  bool standing = sim.stopped || now < sim.stopUntil;
  appStill(a, standing, now);
  if (!standing && a.screen == S_NAV) sim.walked += SIM_SPEED * dt / 1000.0f;

  if (sim.walked >= len) {
    sim.leg++;
    sim.walked = 0;
    appCheckpoint(a, now);
    if (sim.leg < a.count) simNav(a, now);  // next leg ready before Navigasi shows again
    return;
  }
  simNav(a, now);
}

