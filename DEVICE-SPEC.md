# Wayfindr Device — Spec

Started from the interactive prototype `wayfindr.html` (Soekarno-Hatta Terminal 3 demo), then changed by
design decisions made on 29 Nov 2026. Where the device now differs from the prototype, this file wins.

**Summary of the decisions:**
- Two buttons, one job each: **Tolong** (help) and **Eksplorasi** (explore). The 3 front buttons are removed.
- Outputs are the **screen and vibration** only. No speaker, no voice, no screen flash, no LEDs.
- **Voice is done by the smartphone.** The device tells the phone what happened, and the phone speaks it.
- The **trip comes from the smartphone**, including how many checkpoints there are.
- There are **no gate-change alerts** and **no info pages**.
- **Positioning and directions run on the device.** How they work will be decided later (section 9).

> **Scale note.** The prototype drawing gives only one real measurement: the body is **58 mm** wide.
> Every other size here is scaled from that: 460 px in the drawing = 58 mm, so **1 px ≈ 0.126 mm**.
> Treat these sizes as proportions, not engineering drawings.

---

## 1. Body and shape
- **Size:** 58 × 58 mm rounded square, corner radius about 15 mm.
- **Material look:** matte, slightly grainy warm off-white, shading `#F2EFE9` → `#E5E1D8` → `#D3CEC3`.
- **Top clip** (lanyard attachment): dark `#2a2a2a` → `#0e0e0e`, about 8 × 7 mm, sticks out about 5 mm above the body, with a slot about 3.5 × 1.5 mm.
- **Logo:** "wayfindr" plus a yellow dot (`#F7C600`), centred about 3 mm from the bottom edge, letters about 3.5 mm tall.
- **Lanyard:** two grey stitched straps meet at a **yellow clip** (about 6 × 4 mm, with a hook) above the top clip.
  The prototype's "Tanda Bantu" light on the strap is an LED, so it is **removed** with the other LEDs.

## 2. Front
The front now holds only the **screen** and the logo. There are no front buttons and no LEDs.

The prototype's screen opening (52.5 × 28.5 mm) is too short for the chosen panel. The opening must be
**redesigned to fit the 2.4″ panel's visible area, ≈ 49 × 36.7 mm** (section 4). The exact position on the
front is not decided yet.

## 3. Buttons
There are two buttons, one on each side edge. Each does **one thing**, and they're shaped so they can be told
apart by touch.

| Button | Edge | Size | Texture | Colour | What it does |
|---|---|---|---|---|---|
| **Eksplorasi** (explore) | left, upper | 2.9 × 11.6 mm, sticks out 1.8 mm | horizontal ridges about every 1.1 mm | yellow `#F7C600` | Press: show what's nearby. Press again: back to the route. |
| **Tolong** (help) | right, lower | 2.9 × 13.1 mm, sticks out 1.8 mm | raised dots on a 1 mm grid | red `#E8412F` | Hold **2 s** to call for help. |

Positions from the prototype (from the body's top): Eksplorasi 14.6 mm, Tolong 29.3 mm. Check them again once
the new screen opening is placed.

### Tolong (help)
1. Hold the red button. A ring fills on screen for 2 s.
2. Let go before the ring is full: **nothing is sent**.
3. When the ring is full: the request is sent, and the screens go "Bantuan terkirim" (help sent) →
   "Petugas menuju Anda" (staff on the way, with how long) → "<name> di samping Anda" (staff beside you).
4. A sent request **can't be cancelled on the device**. It's cancelled from the phone app or by staff.
5. When help is finished, the device goes back to the route by itself.

### Eksplorasi (explore)
- Press: the screen shows a **radar** with nearby places by clock direction, and a **list of the 3 nearest
  places** with clock direction and distance.
- Press again: back to the route.
- There is no "next place" or "guide me there". With one button, explore only shows what is nearby.

## 4. Screen
- **Panel:** **ILI9341 2.4″ TFT, 240 × 320**, used in **landscape (320 × 240)**, `setRotation(1)`.
  Visible area ≈ 48.96 × 36.72 mm, pixel pitch ≈ 0.153 mm. It's driven by an ESP32-S3.
- **Colours:** black background with white `#F5F5F0` and grey levels `#C2C2BB`, `#5c5c58`, `#2c2c2a`.
  These were designed for an OLED. On a backlit TFT, black shows as dark grey, so check that `#2c2c2a` (the empty
  progress bar and inactive checkpoints) can still be seen on the real panel.
- **Font:** Atkinson Hyperlegible Next.
- **Size:** content is drawn about **22 % larger** than in the prototype, using the panel's extra height.
  Anything the user must read is at least **18 px** (≈ 2.8 mm); main lines are 22 px or more. Exception: the
  distances in the Eksplorasi list are 15 px (kept on purpose).
- **Top bar = destination:** "Menuju **Check-in**" (heading to Check-in) on every trip screen. After a checkpoint
  it shows the next one. Home and Selesai have no top bar. There is **no clock, no time left and no battery icon**
  on the device; the battery level is sent to the phone (section 6).
- **Progress bar:** along the bottom of every trip screen, **one segment per checkpoint** (the number the phone
  sends). Done segments are full, the current one fills as you walk, later ones are dark.
- **Status screens are stacked:** a small icon with a short label, then a full-width title on one line
  (Sudah sampai, Tolong 2–4, Selesai). Navigasi, Pause, Eksplorasi and Tolong 1 keep the big glyph beside the text.
- **Button hints:** a hint about a side button shows a small vertical bar (the button's shape) next to the text,
  and a bar on the **same edge of the screen** as the button.
- **No screen flash.** Events are shown by changing screen plus vibration.

### Screens (10)
Designs: `design/wayfindr-screens-320x240.figcraft` (overview: `design/wayfindr-screens-320x240.png`).

| Screen | What it shows |
|---|---|
| Home | no top bar; wordmark, "Menunggu trip dari ponsel" (waiting for the trip from the phone) |
| Navigasi | big arrow, metres left, instruction |
| Pause | after standing still: offers Eksplorasi, or walk to continue |
| Eksplorasi | radar + 3 nearest places; press again to go back |
| Sudah sampai | "Sudah sampai · 1 dari 5" and the checkpoint name; the top bar already shows the next one |
| Tolong 1 — hold | ring filling while the red button is held |
| Tolong 2 — sent | help sent; cancel from the phone |
| Tolong 3 — on the way | how long, and the staff member's name |
| Tolong 4 — arrived | staff beside you; route continues by itself |
| Selesai | no top bar; "Selamat jalan!", checkpoints done and minutes taken, progress bar full |

## 5. Vibration patterns
Vibration is the device's only signal you don't need to look at. Patterns are on/off times in milliseconds, from
the prototype's `HAP` table.

| Event | Pattern | Feel |
|---|---|---|
| Left turn | `[260]` | one long buzz |
| Right turn | `[70,70,70]` | two short buzzes |
| U-turn | `[70,60,70,60,70]` | three buzzes |
| Lift | `[70,70,70]` | two short buzzes |
| Arrived | `[90,70,90,70,260]` | tap, tap, long |
| Warning | `[320,120,320]` | two long buzzes |
| Help sent | `[500,150,500]` | two very long buzzes |
| New zone | `[40,40,40,40,140]` | cheerful buzz |
| Pause | `[40]` | one tap, then silence |
| New route | `[60,60,60,60,220]` | tap, tap, long |
| Tap | `[25]` | tap |

⚠️ Left turn and right turn feel different, but **right turn and lift have the same pattern**. Pick a different
one for one of them.

**Continuous guidance pulse:** repeats every `0.3 + distance/40` seconds, kept between 0.35 and 2.4 s, so it gets
faster as you get closer.
- On route: light 20 ms pulse.
- Off route: strong 120 ms pulse.

## 6. Smartphone link
The device and the phone talk over **Bluetooth LE** (built into the ESP32-S3), in both directions.

**Phone → device**
- The trip: flight number, route (from → to), boarding time.
- The **list of checkpoints**, in order, with their names. Any number of checkpoints.
- Help status updates from staff: on the way (with name and time), arrived, cancelled.

**Device → phone**
- Events for the phone to **speak**: turn instructions, "destination is near", arrived at a checkpoint, trip
  finished, the nearby places when Eksplorasi is pressed.
- Help request sent (Tolong held 2 s).
- Battery level.

The phone does all speech (Indonesian, `id-ID`), with directions as **clock positions**, for example "arah jam 2"
(2 o'clock). The prototype's speech speed per profile (blind 1.05 · deaf 1.0 · wheelchair 1.0 · elderly 0.86) now
belongs in the phone app.

## 7. Behaviour rules
- The trip **starts when the phone sends it**. There's no start button.
- Turns are shown **12 m before** (and spoken by the phone), with a vibration at **1.5 m**.
- **Arrival warning:** "destination is near" at **20 m**, by vibration and on screen, and spoken by the phone.
- If you stand still for **2 s**, guidance pauses and the screen offers Eksplorasi.
- Wrong turn: the device guides you back to the route. Badly lost: it re-routes after **5 s**.
- Profiles set walking-speed estimates (blind ×1.1 · deaf ×1.25 · wheelchair ×0.95 · elderly ×0.8) and whether
  to route by **lift or escalator** (wheelchair and elderly use lifts).
- Devices are picked up and returned at a **"WayStation"**.
- The **companion app** ("aplikasi pendamping") holds the boarding pass and sends the trip.

## 8. Removed from the prototype
- 3 front buttons (Kembali, Pilih, Lanjut) and their jobs: repeat last message, "where am I", info pages,
  next item and "guide me there" in explore, cancel help on the device.
- Speaker, speech and tones (speech moves to the phone).
- Screen flash for new messages.
- LED strip, power/voice LED and the "Tanda Bantu" light.
- Gate-change alerts and the 5 info pages.

## 9. Still to decide
- **Indoor positioning and directions** (on the device): being tried in `device/wayfindr_nav` — Wi-Fi beacon
  RSSI from fixed anchors, fused with step counting (PDR), guiding in a straight line to each checkpoint with an
  8-direction arrow. Accuracy at airport scale is not proven yet.
- **Heading:** CMPS12 tilt-compensated compass in `device/wayfindr_nav`; also gives the steps.
- **How the help request reaches staff:** through the phone, or a separate link.
- **Electronics:** battery, charging, vibration motor type, thickness, weight, waterproofing.
- **Front layout** around the larger screen opening, and the side-button positions.
