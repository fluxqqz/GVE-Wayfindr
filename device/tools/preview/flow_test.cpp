// PC tests for the screen rules (app.h) and the fake trip (sim.h). Build and run in this folder:
//   g++ -std=gnu++17 -O1 -w -Istubs -I<libraries>/TFT_eSPI -DAPP_LOG=printf flow_test.cpp stubs/stubs.cpp tft.o -o flow_test.exe
//   ./flow_test.exe        (exit code 0 = all passed)
#include <TFT_eSPI.h>
#include <cstring>
TFT_eSPI tft;
TFT_eSprite fb(&tft);
#include "../../LCD_TFT_eSPI/app.h"
#include "../../LCD_TFT_eSPI/sim.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); fails++; } } while (0)

static const char *N[] = {"A", "B", "C"};
static App started() { App a; appTripReceived(a, N, 3, 0); return a; }

void trip_starts_nav() { App a = started(); CHECK(a.screen == S_NAV); CHECK(a.done == 0); }

void still_pauses_after_2s() {
  App a = started();
  appStill(a, true, 1000);
  appTick(a, 2999); CHECK(a.screen == S_NAV);
  appTick(a, 3000); CHECK(a.screen == S_PAUSE);
  appStill(a, false, 3500); CHECK(a.screen == S_NAV);
}

void explore_toggles() {
  App a = started();
  appExplore(a, 10); CHECK(a.screen == S_EXPLORE);
  appExplore(a, 20); CHECK(a.screen == S_NAV);
  appStill(a, true, 100); appTick(a, 2100); CHECK(a.screen == S_PAUSE);
  appExplore(a, 2200); CHECK(a.screen == S_EXPLORE);
  appExplore(a, 2300); CHECK(a.screen == S_PAUSE);
}

void explore_ignored_on_home() { App a; appExplore(a, 0); CHECK(a.screen == S_HOME); appHelpHold(a, true, 0); CHECK(a.screen == S_HOME); }

void hold_released_early_returns() {
  App a = started();
  appExplore(a, 10);
  appHelpHold(a, true, 100); CHECK(a.screen == S_HELP_HOLD);
  appTick(a, 1500); CHECK(a.screen == S_HELP_HOLD);
  appHelpHold(a, false, 1600); CHECK(a.screen == S_EXPLORE);
  appExplore(a, 1700); CHECK(a.screen == S_NAV);  // Eksplorasi still goes back to the route after a short hold
}

void hold_full_sends() {
  App a = started();
  appHelpHold(a, true, 0);
  appTick(a, 1999); CHECK(a.screen == S_HELP_HOLD);
  appTick(a, 2000); CHECK(a.screen == S_HELP_SENT);
  appHelpHold(a, false, 2100); CHECK(a.screen == S_HELP_SENT);
}

void help_flow_returns_to_nav() {
  App a = started();
  appStill(a, true, 0); appTick(a, 2000); CHECK(a.screen == S_PAUSE);
  appHelpHold(a, true, 2100); appTick(a, 4100); CHECK(a.screen == S_HELP_SENT);
  appHelpUpdate(a, HELP_COMING, "Rina", "1", 5000); CHECK(a.screen == S_HELP_COMING); CHECK(strcmp(a.helper, "Rina") == 0);
  appHelpUpdate(a, HELP_ARRIVED, "", "", 6000); CHECK(a.screen == S_HELP_ARRIVED);
  appTick(a, 9999); CHECK(a.screen == S_HELP_ARRIVED);
  appTick(a, 10000); CHECK(a.screen == S_NAV);
}

void help_cancel_goes_nav() {
  App a = started();
  appHelpHold(a, true, 0); appTick(a, 2000);
  appHelpUpdate(a, HELP_CANCELLED, "", "", 2500); CHECK(a.screen == S_NAV);
}

void explore_ignored_during_help() {
  App a = started();
  appHelpHold(a, true, 0); appTick(a, 2000); CHECK(a.screen == S_HELP_SENT);
  appExplore(a, 2100); CHECK(a.screen == S_HELP_SENT);
  appHelpHold(a, true, 2200); CHECK(a.screen == S_HELP_SENT);
}

void checkpoints_then_selesai_then_home() {
  App a = started();
  appCheckpoint(a, 1000); CHECK(a.screen == S_SAMPAI); CHECK(a.done == 1);
  appTick(a, 3999); CHECK(a.screen == S_SAMPAI);
  appTick(a, 4000); CHECK(a.screen == S_NAV);
  appCheckpoint(a, 5000); appTick(a, 8000);
  appCheckpoint(a, 9000); CHECK(a.screen == S_SELESAI);
  appTick(a, 14999); CHECK(a.screen == S_SELESAI);
  appTick(a, 15000); CHECK(a.screen == S_HOME);
}

void nav_dirty_only_on_change() {
  App a = started();
  appNav(a, 40, 0.5f, 0, "Lurus 40 m,", "lalu belok kiri", 0);
  a.dirty = false;
  appNav(a, 40, 0.502f, 0, "Lurus 40 m,", "lalu belok kiri", 50); CHECK(!a.dirty);
  appNav(a, 39, 0.502f, 0, "Lurus 39 m,", "lalu belok kiri", 100); CHECK(a.dirty);
  a.dirty = false;
  appNav(a, 39, 0.502f, -90, "Lurus 39 m,", "lalu belok kiri", 200); CHECK(a.dirty); CHECK(appAnimating(a, 300));
  CHECK(!appAnimating(a, 900));
}

void draw_every_screen() {
  static const Place P[] = {{"Toilet", 2, 25, icon_toilet}};
  App a = started();
  a.places = P; a.placeCount = 1;
  appNav(a, 40, 0.5f, 0, "Lurus 40 m,", "lalu belok kiri", 0);
  appDraw(a, 0);
  appExplore(a, 0); appDraw(a, 0); appExplore(a, 0);
  appStill(a, true, 0); appTick(a, 2000); appDraw(a, 2000); appStill(a, false, 2000);
  appHelpHold(a, true, 2000); appDraw(a, 3000); appTick(a, 4000); appDraw(a, 4000);
  appHelpUpdate(a, HELP_COMING, "Rina, Layanan Khusus", "± 1 menit lagi", 5000); appDraw(a, 5000);
  appHelpUpdate(a, HELP_ARRIVED, "", "", 6000); appDraw(a, 6000); appTick(a, 10000);
  appCheckpoint(a, 11000); appDraw(a, 11000); appTick(a, 14000);
  appCheckpoint(a, 15000); appTick(a, 18000); appCheckpoint(a, 19000); CHECK(a.screen == S_SELESAI); appDraw(a, 19000);
  appTick(a, 25000); appDraw(a, 25000); CHECK(a.screen == S_HOME); CHECK(!a.dirty);
}

// ---- fake trip (sim.h) ----
static uint32_t run(App &a, uint32_t from, uint32_t to, Screen *log = nullptr, int *n = nullptr) {
  for (uint32_t now = from; now <= to; now += 50) {
    Screen before = a.screen;
    simStep(a, now);
    appTick(a, now);
    if (log && a.screen != before && *n < 64) log[(*n)++] = a.screen;
  }
  return to;
}

void full_trip_no_input() {
  App a; simStart(a, 0);
  Screen seen[64]; int n = 0;
  uint32_t now = 0;
  bool finished = false;
  for (; now < 15 * 60000 && !finished; now += 50) {
    Screen before = a.screen;
    simStep(a, now); appTick(a, now);
    if (a.screen != before) { seen[n++] = a.screen; if (a.screen == S_HOME) finished = true; }
  }
  int sampai = 0, selesai = 0, pause = 0;
  for (int i = 0; i < n; i++) { sampai += seen[i] == S_SAMPAI; selesai += seen[i] == S_SELESAI; pause += seen[i] == S_PAUSE; }
  CHECK(seen[0] == S_NAV); CHECK(pause == 1); CHECK(sampai == 4); CHECK(selesai == 1);
  CHECK(finished); CHECK(now < 10 * 60000);
  printf("full trip: %d screen changes, back home after %u s\n", n, now / 1000);
}

void help_mid_trip_resumes() {
  App a; simStart(a, 0);
  run(a, 0, 60000); CHECK(a.screen == S_NAV);
  appHelpHold(a, true, 60000);
  Screen seen[64]; int n = 0;
  run(a, 60050, 76000, seen, &n);
  CHECK(n == 4 && seen[0] == S_HELP_SENT && seen[1] == S_HELP_COMING && seen[2] == S_HELP_ARRIVED && seen[3] == S_NAV);
  CHECK(strcmp(a.helper, "Rina, Layanan Khusus") == 0);
  int m = a.metres;
  run(a, 76050, 79000);
  CHECK(a.metres < m);
}

void restart_clears_help() {
  App a; simStart(a, 0);
  run(a, 0, 20000); appHelpHold(a, true, 20000); run(a, 20050, 26000); CHECK(a.screen == S_HELP_COMING);
  simStart(a, 26000); CHECK(a.screen == S_HOME); CHECK(a.helper[0] == 0);
  run(a, 26050, 29100); CHECK(a.screen == S_NAV); CHECK(a.done == 0);
}

void skip_reaches_checkpoint() {
  App a; simStart(a, 0);
  run(a, 0, 5000); simSkip(a, 5000); run(a, 5050, 5100); CHECK(a.screen == S_SAMPAI); CHECK(a.done == 1);
}

void manual_stop_pauses() {
  App a; simStart(a, 0);
  run(a, 0, 5000); simToggleStop(a, 5000); run(a, 5050, 7100); CHECK(a.screen == S_PAUSE);
  simToggleStop(a, 7100); run(a, 7150, 7200); CHECK(a.screen == S_NAV);
}

void nav_values_ready_when_shown() {  // Navigasi must never be drawn with the previous leg's (or empty) values
  App a; simStart(a, 0);
  uint32_t now = 0;
  for (; a.screen != S_NAV; now += 50) { simStep(a, now); appTick(a, now); }
  CHECK(a.metres == 55); CHECK(a.line1[0] != 0);
  for (; a.screen != S_SAMPAI; now += 50) { simStep(a, now); appTick(a, now); }
  for (; a.screen != S_NAV; now += 50) { simStep(a, now); appTick(a, now); }
  CHECK(a.metres == 90); CHECK(strcmp(a.line1, "Lurus 40 m,") == 0);
}

void skip_before_stop_no_extra_pause() {  // 'n' on leg 2 before halfway must not move the scripted stop into leg 3
  App a; simStart(a, 0);
  uint32_t now = 0;
  for (; a.done < 1 || a.screen != S_NAV; now += 50) { simStep(a, now); appTick(a, now); }
  simSkip(a, now);
  Screen seen[64]; int n = 0;
  run(a, now + 50, now + 20000, seen, &n);
  for (int i = 0; i < n; i++) CHECK(seen[i] != S_PAUSE);
}

int main() {
  fb.setColorDepth(16);
  fb.createSprite(320, 240);
  trip_starts_nav(); still_pauses_after_2s(); explore_toggles(); explore_ignored_on_home();
  hold_released_early_returns(); hold_full_sends(); help_flow_returns_to_nav(); help_cancel_goes_nav();
  explore_ignored_during_help(); checkpoints_then_selesai_then_home(); nav_dirty_only_on_change(); draw_every_screen();
  full_trip_no_input(); help_mid_trip_resumes(); restart_clears_help(); skip_reaches_checkpoint(); manual_stop_pauses(); nav_values_ready_when_shown(); skip_before_stop_no_extra_pause();
  printf(fails ? "%d FAILED\n" : "all passed\n", fails);
  return fails != 0;
}
