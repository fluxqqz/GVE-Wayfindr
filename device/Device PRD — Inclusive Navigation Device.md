# Device PRD — Inclusive Navigation Device

Nov 27, 2026 · @Ryan Pribadi

## Summary

The device is an indoor navigation aid worn on a lanyard: it shows direction with an arrow on its screen, while profile choice, destination choice, and spoken guidance are handled by the website (see the Web PRD). This document covers hardware and firmware only.

**Goals**

- Guide the user to 1 of 4 dummy destinations with a clear arrow (straight, right, left) and a wrong-direction indicator.
- Give a fast way out in an emergency: 1 button that sends an alert to the Admin Dashboard.
- Stay simple and sturdy enough for 4 user groups: visually impaired, hearing impaired, physically disabled, and elderly users.

**Non-goals (this prototype)**

- Dynamic or multi-path routing. The flow stays on 1 fixed path.
- Choosing a travel method (lift, escalator, etc.). Replaced by 4 destinations.

**Status note:** features marked *Research* are not final. The decisions to make are in the Research items section.

## Users and context

The four profiles use the same device, so the physical design must work for all of them without special modes. The right column is a design proposal and needs validation with real users.

| Profile | Main way to receive guidance | Implications for the device (proposed) |
| --- | --- | --- |
| Visually impaired (tuna netra) | Voice (TTS on the phone), vibration | Buttons that can be told apart by touch; vibration as a backup when voice is unclear |
| Hearing impaired (tuna rungu) | Arrow on screen, vibration | Large, high-contrast arrow; vibration as the main signal for wrong direction |
| Physical disability (tuna daksa) | Arrow on screen, voice | Light-touch buttons; lanyard and casing usable without a strong grip |
| Elderly (lansia) | Arrow on screen, voice | Large arrow, one piece of information per screen, large buttons with enough spacing |

**Usage context:** the user picks up the device (already fitted with a lanyard and user marker), taps their phone on the NFC tag, chooses a profile and destination on the website, then walks following the arrow. The device is worn throughout the trip and connected to a power bank.

## Feature scope

Seven features come from the team's list; three of them are still in research. The last two rows are proposed additions because the NFC and pairing features on the web cannot work without them.

| ID | Feature | Status | Notes |
| --- | --- | --- | --- |
| D-01 | Button 1: emergency + calibration | Research | How one button tells the two functions apart is undecided |
| D-02 | Button 2: exploration | In scope | Exact function needs team confirmation |
| D-03 | Screen with direction arrow | In scope | Straight, right, left, plus wrong-direction indicator |
| D-04 | Casing, user marker, lanyard | In scope |  |
| D-05 | Power bank socket as power source | In scope |  |
| D-06 | Direction-finding system | Research | Determines which way the user is facing |
| D-07 | Vibration | Research | Tactile feedback |
| D-08 | NFC tag and unique device ID | Proposed addition | Prerequisite for the web NFC feature |
| D-09 | Server connectivity | Proposed addition | Prerequisite for pairing, direction commands, and emergency |

## Functional requirements

Features that are final are detailed below. Figures marked "proposed target" are not agreed yet and need testing on the prototype. Research features (D-01, D-06, D-07) are detailed only as far as is known; the rest is in Research items.

| ID | Requirement | Acceptance criteria |
| --- | --- | --- |
| D-03.1 | The screen shows one arrow at a time: straight, right, or left | Every direction command from the server shows as the correct arrow; the arrow is clearly readable from the position where the device hangs |
| D-03.2 | The screen shows a wrong-direction indicator that differs from the normal arrows | A tester can tell the wrong-direction indicator from a direction arrow without explanation |
| D-03.3 | The screen changes quickly when a new command arrives | The change shows within 1 second after the command is received (proposed target) |
| D-03.4 | The screen has states for idle, not connected, and arrived | Each state has its own display that does not look like a direction arrow |
| D-01.1 | The emergency button sends an event to the server | The admin receives the event within 2 seconds after the button is used (proposed target); the device signals that the alert was sent |
| D-01.2 | Emergency is not triggered by accident | A brief touch or press while worn does not trigger an alert (final press pattern awaits research) |
| D-02.1 | The exploration button works | Deferred until its function is confirmed (see Open questions) |
| D-05.1 | The device runs fully from a power bank over USB | The device turns on automatically when plugged in and does not shut off during a session (some power banks cut power under low load; needs testing) |
| D-04.1 | The casing protects the electronics and keeps the buttons, screen, and port reachable | Both buttons and the power bank port can be used without opening the casing |
| D-04.2 | The user marker is clearly visible | Staff can recognize the device holder from a distance (marker form needs confirmation) |
| D-04.3 | The lanyard is safe to wear | Lanyard with a breakaway clasp that releases under strong pull (proposed) |
| D-08.1 | The NFC tag stores the website URL with the unique device ID | Android phones and iPhones that tap it open the correct URL; the tag position is marked on the casing |
| D-09.1 | The device connects to the server and reconnects automatically | After Wi-Fi drops and recovers, the device reconnects without user action |
| D-09.2 | The device sends a periodic heartbeat | The Admin Dashboard marks the device offline if the heartbeat is missing for more than 3 intervals (5-second interval, proposed target) |

## Non-functional and physical requirements

Concrete figures for power, weight, and size can only be set after components are chosen and the prototype is measured, so the right column states what must be decided or tested.

| Aspect | Requirement |
| --- | --- |
| Power | Single 5 V source from a power bank over USB. Consumption is measured on the prototype, then sets the runtime per charge |
| Power bank compatibility | Tested on at least 2 common power bank brands, including ones with auto shut-off under low load |
| Ergonomics | Weight and size comfortable to wear all day; figures are set after the first casing is printed |
| Safety | Breakaway lanyard; no sharp edges; the power bank cable does not snag easily |
| Durability | Survives light drops and sweat while walking (proposed, needs testing) |
| Reliability | Starts up to ready state quickly after being plugged in, and recovers on its own if the firmware hangs (watchdog) |
| Privacy | The device stores only a unique ID. No name, profile, or personal data of the user |
| Servicing | Firmware can be updated over USB without opening the casing |

## Web interface

The device and the user's phone do not talk directly: both connect to the server, which sits in the middle. The reasons: NFC only carries a URL, and Web Bluetooth is not supported in iPhone Safari, so the website cannot control the device over Bluetooth on every phone. This is a proposed architecture and needs a team decision (see Open questions).

**Short flow:** the NFC tag on the device holds a URL + device ID, the phone opens it, the server binds the phone session to that ID, then the server sends direction commands to the device and the same text to the phone to be spoken by TTS.

&#91;embedded content: architecture · phone, device, server, dashboard\]

The dashed line is NFC only: the tag on the device passes a URL and ID to the phone. All other messages go through the server.

| Direction | Message | Minimum content | When sent |
| --- | --- | --- | --- |
| Device to server | `heartbeat` | Device ID, status (idle, navigating), power bank level if readable | Every 5 seconds (proposed target) |
| Device to server | `emergency` | Device ID, time | When the emergency button pattern is met |
| Server to device | `session_start` | Device ID, destination ID (1 of 4) | After the user presses Start on the web |
| Server to device | `direction` | STRAIGHT, RIGHT, LEFT, WRONG\_WAY, or ARRIVED | Whenever the instruction changes |
| Server to device | `session_end` | Reason: arrived, cancelled, timeout, or admin reset | When the session ends |
| Device to server | `heading` | The device's facing direction | Only if the direction-finding research (D-06) decides the calculation runs on the server |

Whether the device or the server decides "straight, right, left, wrong way" depends on the direction-finding research. The contract above holds for both: the only difference is whether `heading` is sent.

## Research items

Three features cannot be specified before research is done. Each row states the question to answer, the starting options, and the criteria for choosing.

| Feature | Question | Starting options | Decision criteria |
| --- | --- | --- | --- |
| D-01 Emergency + calibration button | How can one button tell emergency from calibration without false triggers? | Long press for emergency and a short tap for calibration; or a repeated-tap pattern | Zero accidental emergencies in walking tests; doable by visually impaired and physically disabled users; clear feedback that the command was received |
| D-06 Direction-finding system | How does the device know which way the user is facing, so it can detect "wrong way"? | Magnetometer compass (prone to interference from metal indoors, may need calibration, possibly the purpose of the calibration button: hypothesis); magnetometer + IMU; NFC or BLE checkpoints along the path | Heading accuracy on the prototype path; resistance to interference; cost and complexity; measured results recorded |
| D-07 Vibration | Which motor and patterns can be told apart while walking? | ERM or LRA motor; different patterns for left, right, and wrong way | Patterns distinguishable by visually and hearing impaired users while walking; power draw from the power bank; no interference with heading readings |

**Interdependency to watch:** vibration motors and magnets can disturb a magnetometer when placed close together, so D-06 and D-07 must be researched together for board and casing layout.

## Metrics, risks, and open questions

**Prototype success metrics (proposed targets)**

- The arrow on screen changes within 1 second after the server sends a direction command.
- Emergency reaches the Admin Dashboard within 2 seconds, with zero accidental emergencies in walking tests.
- The device stays on and connected through a full test session on a power bank.
- Users from each profile can follow the arrow to the destination without staff help.

**Risks**

| Risk | Impact | Mitigation |
| --- | --- | --- |
| Power bank shuts off by itself under low load | Device goes dark mid-trip | Test several brands; if needed add a small load or choose a power bank with a low-current mode |
| Magnetic interference indoors and from the vibration motor | Wrong arrow and wrong-way detection | Research D-06 and D-07 together; keep the motor away from the sensor; calibration function |
| Weak venue Wi-Fi | Late arrow or emergency not delivered | Connection indicator on screen; automatic resend; test the network before test day |
| Emergency fails to send without the user noticing | User thinks help is coming when it is not | Confirm only after the server acknowledges; automatic resend |
| Lanyard snags | Injury | Breakaway lanyard |

**Open questions**

- [ ] What exactly does the exploration button (D-02) do?
- [ ] What does the "user marker" (D-04) look like: a sticker, casing color, or another marker, and who must be able to see it?
- [ ] Which screen type and size is used for the arrow?
- [ ] Connectivity: venue Wi-Fi and a server (proposed in the Web interface section), or an alternative?
- [ ] How many devices are built for this prototype?

**Work order** (dates not set)

1. Research D-01, D-06, D-07 and test power bank compatibility.
2. Functional prototype: arrow screen, connectivity, NFC tag, heartbeat.
3. Integrate with the web using the message contract; test on a bench.
4. Casing, user marker, lanyard; walking tests with users from all four profiles.
