// PC tests for wayfindr_nav: positioning math (pos.h), guidance (nav.h) and the phone link's map check (link.h).
// Build and run in this folder (tft.o as for preview.cpp):
//   g++ -std=gnu++17 -O1 -w -Istubs -I<libraries>/TFT_eSPI -I<libraries>/ArduinoJson/src -DAPP_LOG=printf nav_test.cpp stubs/stubs.cpp tft.o -o nav_test.exe
//   ./nav_test.exe        (exit code 0 = all passed)
#include <TFT_eSPI.h>
#include <cstring>
TFT_eSPI tft;
TFT_eSprite fb(&tft);
#define POS_NO_HW
#define LINK_NO_BLE
#include "../../wayfindr_nav/app.h"
#include "../../wayfindr_nav/sim.h"
#include "../../wayfindr_nav/pos.h"
#include "../../wayfindr_nav/nav.h"
#include "../../wayfindr_nav/link.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); fails++; } } while (0)
static bool near(float a, float b, float tol = 0.01f) { return fabsf(a - b) <= tol; }

static const char *GATE[] = {"Gate 1"};
static const char *TWO[] = {"Check In", "Gate 1"};

// From (2.5, 0) the gate (2.5, 4) is straight along map +Y, i.e. compass bearing MAP_Y_BEARING.
static float arrowFor(float compass, const char **line1 = nullptr) {
  static App a;
  a = App();
  navTrip(a, GATE, 1, 0);
  navStep(a, true, 2.5f, 0, compass, true, 0);
  if (line1) *line1 = a.line1;
  return a.arrowDeg;
}

void names_ignore_case_and_punctuation() {
  CHECK(navFind("check-in") == 0);
  CHECK(navFind("GATE1") == 2);
  CHECK(navFind("gate 1 ") == 2);
  CHECK(navFind("Gate") == -1);
  CHECK(navFind("Nowhere") == -1);
}

void unknown_checkpoint_refused() {
  App a;
  navStop();
  const char *n[] = {"Check In", "Nowhere"};
  CHECK(!navTrip(a, n, 2, 0));
  CHECK(a.screen == S_HOME);
  CHECK(!navActive());
}

void arrow_has_8_directions() {
  const char *l1;
  CHECK(arrowFor(MAP_Y_BEARING, &l1) == 0); CHECK(!strcmp(l1, "Lurus"));
  CHECK(arrowFor(MAP_Y_BEARING - 45) == 45);
  CHECK(arrowFor(MAP_Y_BEARING - 90, &l1) == 90); CHECK(!strcmp(l1, "Belok kanan"));
  CHECK(arrowFor(MAP_Y_BEARING + 45, &l1) == -45); CHECK(!strcmp(l1, "Serong kiri"));
  CHECK(arrowFor(MAP_Y_BEARING + 135) == -135);
  CHECK(arrowFor(MAP_Y_BEARING - 135) == 135);
  CHECK(arrowFor(MAP_Y_BEARING + 180, &l1) == 180); CHECK(!strcmp(l1, "Putar balik"));
  CHECK(arrowFor(MAP_Y_BEARING + 200) == 180);  // err -200 wraps to +160
}

void arrow_waits_past_sector_edge() {
  App a;
  navTrip(a, GATE, 1, 0);
  navStep(a, true, 2.5f, 0, MAP_Y_BEARING, true, 0);      CHECK(a.arrowDeg == 0);
  navStep(a, true, 2.5f, 0, MAP_Y_BEARING - 25, true, 10); CHECK(a.arrowDeg == 0);   // past 22.5, inside the margin
  navStep(a, true, 2.5f, 0, MAP_Y_BEARING - 31, true, 20); CHECK(a.arrowDeg == 45);
  navStep(a, true, 2.5f, 0, MAP_Y_BEARING - 20, true, 30); CHECK(a.arrowDeg == 45);  // back inside: stays
}

void arrival_needs_a_hold_then_next_leg() {
  App a;
  navTrip(a, TWO, 2, 0);
  navStep(a, true, 0.5f, 1.5f, 0, true, 1000); CHECK(a.screen == S_NAV);
  navStep(a, true, 0.5f, 1.5f, 0, true, 1999); CHECK(a.screen == S_NAV);
  navStep(a, true, 0.5f, 1.5f, 0, true, 2000); CHECK(a.screen == S_SAMPAI); CHECK(a.done == 1);
  appTick(a, 5000); CHECK(a.screen == S_NAV);
  navStep(a, true, 2.5f, 4.0f, 0, true, 6000);
  navStep(a, true, 2.5f, 4.0f, 0, true, 7000); CHECK(a.screen == S_SELESAI); CHECK(!navActive());
}

void leaving_the_radius_resets_the_hold() {
  App a;
  navTrip(a, GATE, 1, 0);
  navStep(a, true, 2.5f, 4.0f, 0, true, 0);
  navStep(a, true, 2.5f, 1.0f, 0, true, 500);   // out again
  navStep(a, true, 2.5f, 4.0f, 0, true, 900);
  navStep(a, true, 2.5f, 4.0f, 0, true, 1500); CHECK(a.screen == S_NAV);
  navStep(a, true, 2.5f, 4.0f, 0, true, 1900); CHECK(a.screen == S_SELESAI);
}

void fill_and_metres_follow_distance() {
  App a;
  navTrip(a, GATE, 1, 0);
  navStep(a, true, 2.5f, 0, 0, true, 0);    CHECK(a.metres == 4); CHECK(near(a.fill, 0));
  navStep(a, true, 2.5f, 2.0f, 0, true, 10); CHECK(a.metres == 2); CHECK(near(a.fill, 0.5f));
  navStep(a, true, 2.5f, 3.0f, 0, true, 20); CHECK(!strcmp(a.line2, "hampir sampai"));
}

void standing_still_pauses() {
  App a;
  navTrip(a, GATE, 1, 0);
  navStep(a, true, 2.5f, 0, 0, false, 0);
  appTick(a, 1999); CHECK(a.screen == S_NAV);
  appTick(a, 2000); CHECK(a.screen == S_PAUSE);
  navStep(a, true, 2.5f, 0, 0, true, 2100); CHECK(a.screen == S_NAV);
}

void no_fix_says_searching() {
  App a;
  navTrip(a, GATE, 1, 0);
  navStep(a, false, 0, 0, 0, true, 0);
  CHECK(!strcmp(a.line1, "Mencari posisi"));
}

void sim_does_not_walk_a_nav_trip() {
  App a;
  simStart(a, 0, true);
  simStep(a, 3000);              // demo trip starts by itself
  CHECK(a.screen == S_NAV); CHECK(sim.active);
  simRelease();
  navTrip(a, GATE, 1, 3000);
  for (uint32_t t = 3000; t < 200000; t += 500) simStep(a, t);
  CHECK(a.done == 0); CHECK(a.screen == S_NAV);
}

void link_checks_map_before_replacing_trip() {
  App a;
  CHECK(linkHandle(a, R"({"disability_code":"deaf","destination_code":"x","checkpoints":["Check-in","Gate 1"]})", 0));
  CHECK(a.count == 2); CHECK(!strcmp(a.names[0], "Check-in")); CHECK(navActive());
  CHECK(!linkHandle(a, R"({"disability_code":"deaf","destination_code":"x","checkpoints":["Gate 1","Mars"]})", 10));
  CHECK(a.count == 2); CHECK(!strcmp(a.names[0], "Check-in"));  // old trip untouched
  CHECK(linkHandle(a, R"({"disability_code":"deaf","destination_code":"gate1"})", 20));
  CHECK(a.count == 1); CHECK(!strcmp(a.names[0], "gate1"));
  CHECK(!linkHandle(a, R"({"disability_code":"deaf","destination_code":"gate2"})", 30));
}

void distance_model() {
  CHECK(near(rssiToDistance(-27, -27, 2.7f), 1.0f));
  CHECK(near(rssiToDistance(-54, -27, 2.7f), 10.0f, 0.01f));
  CHECK(near(horizontalDistance(1.0f, POS_RX_Z), 1.0f));
}

void trilateration_finds_exact_point() {
  Cand c[3];
  for (int i = 0; i < 3; i++)
    c[i] = {-30.0f - i, MAP_ANCHORS[i].x, MAP_ANCHORS[i].y, hypotf(1.0f - MAP_ANCHORS[i].x, 2.0f - MAP_ANCHORS[i].y)};
  float x, y, rms;
  centroid(c, 3, x, y);
  CHECK(trilaterate(c, 3, x, y, rms));
  CHECK(near(x, 1.0f, 0.02f)); CHECK(near(y, 2.0f, 0.02f)); CHECK(rms < 0.02f);
}

void ekf_gates_then_reseeds() {
  ekf.init = false; rejStreak = 0; fixN = 0;
  CHECK(ekfUpdate(1, 1, 1)); CHECK(near(ekf.x, 1));
  CHECK(ekfUpdate(1.5f, 1, 1)); CHECK(ekf.x > 1 && ekf.x < 1.5f);  // pulled part way
  float x = ekf.x;
  CHECK(!ekfUpdate(10, 10, 1)); CHECK(near(ekf.x, x));   // far: rejected
  CHECK(!ekfUpdate(10, 10, 1));
  CHECK(ekfUpdate(10, 10, 1)); CHECK(near(ekf.x, 10));   // 3rd agreeing reject: re-seed
}

void step_moves_along_heading() {
  ekfInit(0, 0, 1);
  stepLen = 0.5f;
  bearing = MAP_Y_BEARING;       pdrStep(); CHECK(near(ekf.x, 0)); CHECK(near(ekf.y, 0.5f));
  bearing = MAP_Y_BEARING + 90;  pdrStep(); CHECK(near(ekf.x, 0.5f)); CHECK(near(ekf.y, 0.5f));
  CHECK(ekf.p00 > 1 && ekf.p11 > 1);  // uncertainty grows
}

void step_detector_trough_then_peak() {
  accSlowInit = false; stepCount = 0; lastStepMs = 0; stepArmed = false; stepRun = 0;
  uint32_t t = 0;
  for (int i = 0; i < 100; i++) stepFeed(1.0f, t += 10);
  CHECK(stepCount == 0); CHECK(!moving);
  stepFeed(1.10f, t += 10); CHECK(stepCount == 0);          // peak without a trough
  stepFeed(0.95f, t += 10); CHECK(stepFeed(1.10f, t += 10)); CHECK(stepCount == 1); CHECK(moving);
  stepFeed(0.95f, t += 10); CHECK(!stepFeed(1.10f, t += 10)); // too soon after the last
  t += 400;
  stepFeed(0.95f, t); CHECK(stepFeed(1.10f, t += 10)); CHECK(stepCount == 2);
  for (int i = 0; i < 130; i++) stepFeed(1.0f, t += 10);
  CHECK(!moving);
}

void fix_needs_three_anchors() {
  ekf.init = false; rejStreak = 0; fixN = 0;
  for (int i = 0; i < MAP_N; i++) posAnchors[i] = {};
  for (uint32_t t = 0; t < 600; t += 200) { posAddSample(0, -40, t); posAddSample(1, -45, t); }
  CHECK(!posFix(600)); CHECK(!ekf.init);
  for (uint32_t t = 0; t < 600; t += 200) posAddSample(2, -45, t);
  CHECK(posFix(600)); CHECK(ekf.init);
  CHECK(!posFix(600 + POS_STALE_MS + 1));  // all stale
}

int main() {
  names_ignore_case_and_punctuation();
  unknown_checkpoint_refused();
  arrow_has_8_directions();
  arrow_waits_past_sector_edge();
  arrival_needs_a_hold_then_next_leg();
  leaving_the_radius_resets_the_hold();
  fill_and_metres_follow_distance();
  standing_still_pauses();
  no_fix_says_searching();
  sim_does_not_walk_a_nav_trip();
  link_checks_map_before_replacing_trip();
  distance_model();
  trilateration_finds_exact_point();
  ekf_gates_then_reseeds();
  step_moves_along_heading();
  step_detector_trough_then_peak();
  fix_needs_three_anchors();
  printf(fails ? "%d failed\n" : "all passed\n", fails);
  return fails != 0;
}
