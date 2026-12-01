# Dummy trip flow — design

30 Nov 2026 · short design (small change)

## Why
See the 10 screens follow each other the way a real trip would, on the real device, before the phone link
exists. The screen logic written now must survive: later the phone (BLE) and positioning replace only the fake
data source.

## Goals
- A fake trip plays by itself: Home → trip arrives → Navigasi (metres count down, arrow turns) → Pause after
  standing still → Sudah sampai at each checkpoint → … → Selesai → Home, then loops.
- Eksplorasi and Tolong react to real input at any moment during a trip.
- Every screen uses its live values (destination, checkpoint count/progress, metres, instruction, places,
  helper name), never fixed demo text.

## Non-goals
- No BLE, no phone, no positioning, no vibration motor (vibration events are printed to Serial only).
- No new screens or visual changes.

## Approaches
- **A. Scripted walk + real input (chosen).** A screen-rules layer driven by events; a fake trip makes the
  events. Most code, but it is the code the real firmware keeps.
- B. Timed slideshow in trip order. Quick, but tests nothing and is thrown away later.
- C. Every event typed in Serial Monitor. Full control, tedious; kept only as a few shortcut keys in A.

## Design
**Files** (in `LCD_TFT_eSPI/`):
- `app.h` — the device state (trip, current leg, metres, instruction, help stage, which screen) and the rules
  that pick the screen. Only takes events: `tripReceived`, `walked(m)`, `stopped/moving`, `turnAhead`,
  `checkpointReached`, `exploreButton`, `helpHold(progress)`, `helpUpdate(stage, name, eta)`.
- `sim.h` — the fake trip, and BOOT/Serial input. Turns time into events for `app.h`.
- `.ino` — setup, then each loop: read input, step the sim, draw if needed.

**Fake trip:** 5 checkpoints, Drop Bagasi → Check-in → Imigrasi → Keamanan → Gate B12. Each leg is 2–3
straight segments (20–45 m) with a left/right turn between them, walked at ~1.4 m/s. A turn is announced 12 m
before (instruction "Belok kanan", arrow turns that way), then the arrow goes back to straight. One scripted
2 s stop on leg 2 triggers Pause; walking resumes after 4 s. At each checkpoint: Sudah sampai for 3 s. After
the last: Selesai (real minutes taken) for 6 s → Home for 3 s → trip starts again.

**Eksplorasi:** fixed nearby places from the design (Toilet, Area Duduk, Titik Kumpul, Kursi Tunggu); the
destination diamond uses the current arrow angle and metres left. Press again → back to the route. Walking
is frozen while it shows.

**Tolong:** ring fills while held 2 s; let go early → nothing sent. When full: sent → 3 s later "± 1 menit
lagi / Rina, Layanan Khusus" (fake staff update) → 6 s later "Bantuan tiba" → 4 s later back to the route.
Walking is frozen during help. Can't be cancelled on the device (spec); Serial `x` stands in for a phone cancel.

**Input (until the two buttons are wired):**
- BOOT (GPIO0): short press (released < 0.4 s) = Eksplorasi. Held past 0.4 s = Tolong; the 2 s ring starts then.
- Serial (115200): `e` Eksplorasi · `t` Tolong (plays a full 2 s hold) · `x` cancel help · `p` stand still /
  walk · `n` skip to the next checkpoint · `r` restart the trip.
- When the real buttons are wired, only their pin numbers change.

**Drawing:** redraw when anything shown changes, and every frame while something animates (arrow turning,
ring filling); otherwise leave the screen alone.

**Serial log:** every screen change and vibration event (`VIB left turn`, `VIB arrived` …) is printed, so
the flow can be checked without watching the screen.

**PC check:** the same `app.h` + `sim.h` run in the PC preview with scripted presses and save the whole flow
as a GIF, so it can be seen before uploading.

## Left to the builder
Exact segment lengths and turn directions, frame-rate limit, and how the Serial log is worded.
