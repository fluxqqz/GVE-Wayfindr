# Dummy Trip Flow Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A fake 5-checkpoint trip drives the 10 Wayfindr screens through real screen rules, with BOOT and Serial as button stand-ins.

**Architecture:** `app.h` holds the device state and the rules that pick a screen; it changes only through event functions and a `tick`. `sim.h` is the fake world (trip, walking, scripted stop, fake staff updates) that calls those events. The `.ino` reads BOOT and Serial, steps the sim, and redraws only when needed. The PC harness (`device/tools/preview`) runs the same headers for tests and a GIF.

**Tech Stack:** Arduino C++ (ESP32-S3, TFT_eSPI 2.5.43), g++ (WinLibs) for the PC harness, Python + Pillow for the GIF.

**Spec:** `device/docs/2026-11-30-dummy-flow-design.md`

## Global Constraints
- Do **not** compile the Arduino sketch (user builds and uploads in Arduino IDE). Only the PC harness is built.
- `app.h` and `sim.h` must build on the PC: no `millis()`, `Serial` or pins inside them. Time is passed in as `uint32_t now` (ms). Logging goes through `APP_LOG(fmt, ...)`, defined as `Serial.printf` unless already defined (PC defines it as `printf`).
- No visual changes to `screens.h`; only call its existing functions.
- Timings from the spec: still 2 s → Pause; Sudah sampai 3 s; Selesai 6 s; Home 3 s before the trip restarts; help: hold 2 s, sent → coming after 3 s, coming → arrived after 6 s, arrived → route after 4 s; turn shown 12 m before; walking 1.4 m/s; BOOT tap < 0.4 s.
- Checkpoints in order: `Drop Bagasi`, `Check-in`, `Imigrasi`, `Keamanan`, `Gate B12`.
- Fake staff update: name `Rina, Layanan Khusus`, ETA `± 1 menit lagi`.
- Not a git repo: no commit steps.

PC build (from `device/tools/preview`, `tft.o` already built):
```
g++ -std=gnu++17 -O1 -w -Istubs -ID:/Arthatronic/libraries/TFT_eSPI -DAPP_LOG=printf <file>.cpp stubs/stubs.cpp tft.o -o <file>.exe
```

## Review Focus
1. Tolong held from Eksplorasi, Pause or Sudah sampai, then released early → back to that same screen, nothing sent.
2. Help finishes (arrived → 4 s) while the trip was in Eksplorasi/Pause → lands on Navigasi, walking resumes (not stuck frozen).
3. BOOT tap or Serial `e` during any help screen → ignored (help can't be cancelled or interrupted on the device).
4. Eksplorasi/Tolong on Home or Selesai → ignored.
5. Serial `r` during help or Eksplorasi → clean restart, no leftover help/hold state.

---

### Task 1: Screen rules (`app.h`) with PC tests

**Files:**
- Create: `device/LCD_TFT_eSPI/app.h`
- Test: `device/tools/preview/flow_test.cpp`

**Interfaces:**
- Consumes: `screens.h` — `Trip`, `Place`, `screenHome()`, `screenNavigasi(const Trip&, int metres, const char*, const char*, float deg)`, `screenPause(const Trip&)`, `screenEksplorasi(const Trip&, const Place*, int, float destDeg, int destMetres)`, `screenSampai(const Trip&, const char *reached)`, `screenTolongHold(const Trip&, float progress, const char *secondsLeft)`, `screenTolong(const Trip&, Glyph, label, title, hint)`, `screenSelesai(int checkpoints, int minutes)`.
- Produces:
  ```cpp
  enum Screen { S_HOME, S_NAV, S_PAUSE, S_EXPLORE, S_SAMPAI, S_HELP_HOLD, S_HELP_SENT, S_HELP_COMING, S_HELP_ARRIVED, S_SELESAI };
  enum HelpUpdate { HELP_COMING, HELP_ARRIVED, HELP_CANCELLED };
  struct App {
    Screen screen = S_HOME, back = S_NAV;   // back: where hold/explore/help return to
    const char *const *names = nullptr; int count = 0, done = 0;
    int metres = 0; float fill = 0, arrowDeg = 0;
    char line1[32] = "", line2[32] = "", helper[40] = "", eta[24] = "";
    const Place *places = nullptr; int placeCount = 0;
    uint32_t since = 0, tripStart = 0, holdStart = 0, stillSince = 0;
    bool still = false, dirty = true;
    float arrowFrom = 0; uint32_t arrowSince = 0;   // arrow turn animation
  };
  void appTripReceived(App&, const char *const *names, int count, uint32_t now);
  void appNav(App&, int metres, float fill, float arrowDeg, const char *line1, const char *line2, uint32_t now);
  void appStill(App&, bool still, uint32_t now);
  void appCheckpoint(App&, uint32_t now);
  void appExplore(App&, uint32_t now);
  void appHelpHold(App&, bool held, uint32_t now);
  void appHelpUpdate(App&, HelpUpdate, const char *helper, const char *eta, uint32_t now);
  void appTick(App&, uint32_t now);
  bool appWalking(const App&);           // true only on S_NAV and S_PAUSE (sim walks only then)
  bool appAnimating(const App&, uint32_t now);  // hold ring filling, or arrow turn < 600 ms old
  void appDraw(App&, uint32_t now);      // clears fb, draws the current screen, clears dirty
  void vib(const char *event);           // APP_LOG("VIB %s\n", event)
  ```

Rules (`go(app, screen, now)` helper sets `screen`, `since`, `dirty`, logs `SCREEN <name>`):
- `appTripReceived`: `done=0`, `tripStart=now`, clear help/hold/still, → NAV, `vib("new route")`.
- `appNav`: store values; `dirty` only if int metres, `fill` in 1 % steps, either line, or arrow target changed. A new arrow target starts the turn animation (`arrowFrom` = shown angle, `arrowSince=now`); drawn with the existing ease-out-back over 600 ms.
- `appStill(true)` starts `stillSince`; `appTick` moves NAV → PAUSE after 2000 ms still (`vib("pause")`). `appStill(false)` on PAUSE → NAV.
- `appCheckpoint`: `done++`, `vib("arrived")`; `done == count` → SELESAI, else → SAMPAI. `appTick`: SAMPAI 3000 ms → NAV; SELESAI 6000 ms → HOME.
- `appExplore`: NAV/PAUSE → EXPLORE (`back` = that screen); EXPLORE → `back`; elsewhere ignored. `vib("tap")`.
- `appHelpHold(true)` on NAV/PAUSE/EXPLORE/SAMPAI → HELP_HOLD (`back` = that screen, `holdStart=now`); ignored elsewhere. `appHelpHold(false)` on HELP_HOLD before full → `back`. `appTick` on HELP_HOLD at 2000 ms → HELP_SENT, `vib("help sent")`.
- `appHelpUpdate`: COMING on SENT → HELP_COMING (store helper/eta); ARRIVED on SENT/COMING → HELP_ARRIVED; CANCELLED on any help screen → NAV. `appTick`: HELP_ARRIVED 4000 ms → NAV.
- Any return to NAV from a help screen, or from SAMPAI, goes to NAV (never back to EXPLORE/PAUSE).
- `appDraw` per screen: `Trip{names[min(done,count-1)], count, done, fill}`; SAMPAI shows `names[done-1]` as reached; HOLD shows progress `(now-holdStart)/2000` and seconds left `"%.1f"`; SENT/COMING/ARRIVED use the exact texts in `LCD_TFT_eSPI.ino` cases 6–8 with `helper`/`eta`; EXPLORE uses `places`, `arrowDeg`, `metres`; SELESAI minutes = `(now - tripStart)/60000`, at least 1.

- [ ] **Step 1: Write `flow_test.cpp`** — `#define APP_LOG printf`, include `app.h`, a fake `fb` sprite (like `preview.cpp`), and `static int fails; #define CHECK(c) …` printing the line on failure; `main` returns `fails != 0`. Tests, each on a fresh `App a; const char *N[] = {"A","B","C"};` after `appTripReceived(a, N, 3, 0)`:
  - `trip_starts_nav`: `a.screen == S_NAV && a.done == 0`.
  - `still_pauses_after_2s`: `appStill(a,true,1000)`; `appTick(a,2999)` → NAV; `appTick(a,3000)` → PAUSE; `appStill(a,false,3500)` → NAV.
  - `explore_toggles`: `appExplore` → EXPLORE; again → NAV. From PAUSE → EXPLORE → back to PAUSE.
  - `explore_ignored_on_home`: fresh `App`, `appExplore` → HOME.
  - `hold_released_early_returns` (Review 1): go EXPLORE, `appHelpHold(true,100)`, `appTick(1500)`, `appHelpHold(false,1600)` → EXPLORE.
  - `hold_full_sends`: `appHelpHold(true,0)`, `appTick(2000)` → HELP_SENT; `appHelpHold(false,2100)` → still HELP_SENT.
  - `help_flow_returns_to_nav` (Review 2): from PAUSE hold → SENT → `appHelpUpdate(COMING,"Rina","1")` → HELP_COMING, `strcmp(a.helper,"Rina")==0` → ARRIVED → `appTick(+3999)` ARRIVED, `appTick(+4000)` → NAV.
  - `explore_ignored_during_help` (Review 3): on HELP_SENT, `appExplore` → HELP_SENT.
  - `checkpoints_then_selesai_then_home`: `appCheckpoint` → SAMPAI, done 1; `appTick(+3000)` → NAV; two more → SELESAI; `appTick(+6000)` → HOME.
  - `draw_every_screen`: drive through every `Screen` value and call `appDraw` on each without crashing.
- [ ] **Step 2: Build it** — expect a compile error (`app.h` missing).
- [ ] **Step 3: Write `app.h`** to the interfaces and rules above; `#include "screens.h"`; `#ifndef APP_LOG` → `#define APP_LOG(...) Serial.printf(__VA_ARGS__)`. Move `easeOutBack` here from the `.ino`.
- [ ] **Step 4: Build and run `flow_test.exe`** — expect exit code 0 and no `FAIL` lines.

### Task 2: Fake trip (`sim.h`) with a full-run test

**Files:**
- Create: `device/LCD_TFT_eSPI/sim.h`
- Modify: `device/tools/preview/flow_test.cpp` (add tests)

**Interfaces:**
- Consumes: Task 1's `App` and `app*` functions.
- Produces:
  ```cpp
  void simStart(App&, uint32_t now);      // reset; trip arrives after 3 s on Home
  void simStep(App&, uint32_t now);       // call every loop; advances by real elapsed time
  void simSkip(App&, uint32_t now);       // Serial 'n': finish the current leg now
  void simToggleStop(App&, uint32_t now); // Serial 'p': stand still / walk
  ```

Data: `struct Seg { float m; int turn; };` (`turn`: -90 left, 90 right, 0 = leg ends at checkpoint). Five legs of 2–3 segments, 20–45 m each, mixing left and right. Places: the four from the design (`Toilet` 2/25 with `icon_toilet`, `Area Duduk` 11/25, `Titik Kumpul` 4/40, `Kursi Tunggu` 8/54), set on `App` in `simStart`.

Behaviour of `simStep`:
- On HOME for 3000 ms → `appTripReceived` with the 5 names.
- While `appWalking(a)` and not stopped: walk 1.4 m/s × elapsed; else elapsed time is dropped (frozen during explore/help/Sampai).
- Each step → `appNav(metres left in leg, fill = walked/legLength, arrow, line1, line2)`:
  - more than 12 m to a turn: arrow 0, `"Lurus %d m,"` / `"lalu belok kiri"` or `"lalu belok kanan"`;
  - within 12 m of a turn: arrow = turn, `"Belok kiri"`/`"Belok kanan"` / `"dalam %d m"`; `vib("left turn")`/`vib("right turn")` once at 1.5 m;
  - last segment: arrow 0, `"Lurus %d m,"` / `"lalu sampai"`.
- Leg finished → `appCheckpoint`; next leg starts when NAV is shown again.
- Scripted stop: halfway through leg 2 (index 1), once per trip, stand still 6 s (`appStill(true)` … `appStill(false)`).
- Fake staff: HELP_SENT for 3000 ms → `appHelpUpdate(HELP_COMING, "Rina, Layanan Khusus", "± 1 menit lagi")`; HELP_COMING for 6000 ms → `HELP_ARRIVED`.
- `simStart` also clears any help/hold state on `App` (Review 5).

- [ ] **Step 1: Add tests** — `full_trip_no_input`: `simStart(a,0)`, loop `now` by 50 ms up to 15 min calling `simStep`+`appTick`, record screen changes; CHECK the sequence contains HOME, NAV, PAUSE, five SAMPAI/SELESAI arrivals (4 SAMPAI + 1 SELESAI), ends back on HOME, and total sim time < 10 min. `help_mid_trip_resumes`: run to 60 s, `appHelpHold(true)`, run 12 s more with `simStep`+`appTick` → back on NAV, and metres keeps decreasing afterwards. `restart_clears_help` (Review 5): on HELP_COMING, `simStart` → HOME and `helper[0]==0`.
- [ ] **Step 2: Build** — expect a compile error (`sim.h` missing).
- [ ] **Step 3: Write `sim.h`.**
- [ ] **Step 4: Build and run** — exit code 0, no `FAIL`.

### Task 3: Sketch wiring (BOOT, Serial, redraw only when needed)

**Files:**
- Modify: `device/LCD_TFT_eSPI/LCD_TFT_eSPI.ino` (replace `drawDemo`, `easeOutBack` and the demo `loop`)

**Interfaces:**
- Consumes: `App`, `appTick`, `appDraw`, `appAnimating`, `appExplore`, `appHelpHold`, `appHelpUpdate`, `simStart`, `simStep`, `simSkip`, `simToggleStop` (Tasks 1–2).

- [ ] **Step 1: Input** — `const int BTN_BOOT = 0;` (`INPUT_PULLUP`, LOW = pressed, 20 ms debounce). Pressed and released before 400 ms → `appExplore`. Still pressed at 400 ms → `appHelpHold(true)`; on release → `appHelpHold(false)`. Serial: `e` explore, `t` fake hold (`appHelpHold(true)` now, `appHelpHold(false)` 2100 ms later), `x` → `appHelpUpdate(HELP_CANCELLED, "", "")`, `p` → `simToggleStop`, `n` → `simSkip`, `r` → `simStart`. Print the key list once in `setup`.
- [ ] **Step 2: Loop** — `now = millis()`; input; `simStep`; `appTick`; if `a.dirty || appAnimating(a, now)` → `appDraw` + `fb.pushSprite(0,0)`. Keep the existing sprite setup with 8-bit fallback.
- [ ] **Step 3: Check** — not compiled (constraint). Re-read the sketch against Tasks 1–2 interfaces: every call matches a declared signature; no leftover demo code.

### Task 4: Whole-flow GIF on the PC

**Files:**
- Create: `device/tools/preview/flow.cpp`, `device/tools/preview/flow_gif.py`

**Interfaces:**
- Consumes: Tasks 1–2; the `save()` PPM approach from `preview.cpp`.

- [ ] **Step 1: `flow.cpp`** — `simStart`, then step `now` by 50 ms; scripted input: `appExplore` at 40 s and again at 46 s, `appHelpHold(true)` at 70 s (held to full); run until the trip has looped back to HOME + 2 s. Save a frame to `out/flow/NNNNN.ppm` every 200 ms of sim time (4 frames per second of sim → GIF played at 20 fps = 5× speed), plus every 50 ms while `appAnimating`.
- [ ] **Step 2: `flow_gif.py`** — `python -I flow_gif.py out/flow out/flow.gif`: load frames in order, merge consecutive identical frames into one longer frame, save with Pillow (`duration` per frame, `loop=0`, `optimize=True`).
- [ ] **Step 3: Run both** — expect `out/flow.gif` exists. Open a few frames: Home, Navigasi with the arrow turned, Pause, Eksplorasi, the hold ring, Tolong 3 showing `Rina, Layanan Khusus`, Sudah sampai `Drop Bagasi`, Selesai. Send `flow.gif` to the user.
