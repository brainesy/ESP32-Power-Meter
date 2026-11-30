# Solix S2000 Bluetooth Gauge — Design

Date: 2026-11-09
Status: ready for owner approval

## Intent

A small round desk gauge for an Anker Solix S2000 power station. It runs on a
JCZN ESP32-2424S012 board (ESP32-C3 with a 1.28" round touch display), talks
to the S2000 directly over Bluetooth Low Energy, and shows the live battery
state. One touch gesture switches the S2000's AC output on or off.

Why: the only way to see these numbers today is the Anker phone app, which
needs an Anker account and, for most features, an internet connection. The
owner wants a glanceable, always-on display that works with no cloud, no
Wi-Fi and no account.

## Goals

1. Show, live: battery state of charge (%), time remaining (to empty while
   discharging, to full while charging), total input watts, total output
   watts, and whether AC output is on.
2. Switch AC output on and off from the touch screen, guarded against
   accidental touches.
3. Work entirely over BLE. No Wi-Fi, no internet, no Anker account.
4. Survive reboots and power cycles without user action: reconnect and
   resume display silently.
5. First-time setup needs nothing more than following an on-screen prompt.

## Non-goals

- Controlling anything other than AC output (no DC/USB switching, charge
  limits, light bar, display settings).
- Showing per-port detail, cell voltages, temperatures, or history graphs.
- Supporting more than one power station, or other Anker models.
- Wi-Fi, MQTT, Home Assistant, or any network interface.
- Battery operation of the gauge itself. It is USB powered.

## Anti-goals (what would make this a failure even if it "works")

- Toggling AC output by accident. A brush of the screen must never cut power
  to whatever is plugged in.
- Sending an AC command whose effect on the S2000 is unknown and leaving the
  user guessing. If the command is not verified, the UI must say so.
- Silently losing the S2000 and showing stale numbers as if they were live.
- Being so heavy on the C3 that the UI stutters or the BLE link drops.

## Constraints

### Hardware (fixed)

JCZN ESP32-2424S012, capacitive touch variant ("ESP32-2424S012C").

| Part | Detail |
|---|---|
| MCU | ESP32-C3-MINI-1U: single RISC-V core, 160 MHz, 400 KB SRAM, 4 MB flash, no PSRAM |
| Display | 1.28" round IPS, 240×240, GC9A01 controller, SPI |
| Touch | CST816D capacitive, I2C address 0x15 |
| Power | 5 V over USB-C |

Pin map (from community documentation of this board):

| Signal | GPIO |
|---|---|
| LCD SCLK | 6 |
| LCD MOSI | 7 |
| LCD CS | 10 |
| LCD DC | 2 (strapping pin; fine as an output after boot) |
| LCD backlight | 3 (PWM-capable) |
| LCD RST | not broken out; tied to EN (verify on the board) |
| Touch SDA | 4 |
| Touch SCL | 5 |
| Touch INT | 0 |
| Touch RST | 1 |
| User button | 9 |

The builder must verify the LCD reset wiring and the touch I2C address on the
actual board before relying on them.

### Memory and CPU

The C3 must run the NimBLE host, an mbedTLS ECDH + AES-GCM session, and LVGL
at the same time, in 400 KB SRAM with no PSRAM. The UI must therefore use a
partial LVGL draw buffer (e.g. 240×40 px, double-buffered, ~38 KB) rather
than a full frame buffer, and keep fonts and images to a handful of built-in
LVGL fonts. The NimBLE host should be configured for exactly one central
connection and no peripheral role.

### The S2000 BLE protocol

There is no official Anker API of any kind. The protocol is proprietary and
encrypted. The only documentation is community reverse-engineering, chiefly
the open pull request adding the S2000 (Anker model code **AS220**) to the
SolixBLE Python library (flip-dots/SolixBLE#65, source branch
`moorecp/SolixBLE` `add-as220-s2000`, pinned at commit
`7a1780b287c20846371318773e130a0001e98053`, file `SolixBLE/devices/as220.py`),
which was derived from live traffic captures and confirmed on real hardware.
The maintainer has asked for a rebase onto a packet-handling rewrite, so the
builder must read the pinned commit, not the PR head. That PR, and the SolixBLE
`PrimeDevice` and C1000 Gen 2 code it reuses, are the protocol specification
for this project. The builder must read them; this document only summarises
what they establish.

Known facts, as of 2026-11-09:

- **Transport:** GATT. The S2000 advertises as an Anker SOLIX device; the
  service and characteristic UUIDs are those used by SolixBLE's Prime-family
  devices (write characteristic for commands, notify characteristic for
  responses and telemetry). Take the exact UUIDs from the SolixBLE source.
- **Session setup:** ECDH (P-256) key agreement followed by an AES-GCM
  session layer. The S2000 uses the Prime-family scheme: a fixed public key
  beginning `b8ff…` and an AAD beginning `3322…`; the session key is
  `secret[0:16]` and the nonce is `secret[16:28]`. These constants are in the
  PR and SolixBLE source.
- **Binding:** the S2000 is single-owner. It only streams telemetry to a
  client whose UUID it has been bound to. Binding is local (no Anker account):
  the client sends a registration handshake (opcodes 0x22 / 0x27 / 0x23)
  carrying a client UUID and the device serial, then the user presses the
  S2000's power button once within a short window. The device serial is **not**
  user-supplied: the S2000 sends it in its `0x4829` device-info response
  (TLV field `a4`) during the unauthenticated negotiation, before binding, and
  again in the `0x4823` payload (field `a1`). The client UUID is any UUID the
  gauge generates once and stores. So first-run setup needs no typed input. Binding the gauge replaces
  the phone app's binding, and vice versa. The owner has accepted this.
- **Telemetry:** after binding, a `0x4100` subscribe starts fragmented
  `0xc900` / `0xc421` telemetry packets using the C1000 Gen 2 framing, with
  TLV-encoded fields. Fields decoded by the PR include: battery %, charging
  status (idle / charging / discharging), `ac_power_in`, `solar_power_in`,
  `ac_power_out`, `usb_power` (aggregate), total power out, `ac_output`
  on/off, `usb_output`, `time_remaining`, serial, model, temperature.
- **Control:** the AC output on/off command for the S2000 has **not** been
  verified. The PR author never toggled AC during capture, so the command
  layout is inherited from the C1000 Gen 2 and is an educated guess.

Derived values for this project:

- Input watts = `ac_power_in` + `solar_power_in`.
- Output watts = total power out if present, else `ac_power_out` + `usb_power`.
- Time remaining = `time_remaining`, labelled "to empty" or "to full" from
  `charging_status`.

### Software stack (owner left these to the builder; these are the calls)

| Layer | Choice | Why |
|---|---|---|
| Build | PlatformIO, `espressif32` platform, ESP-IDF framework (`framework = espidf`) | Reproducible builds, sdkconfig control for NimBLE/mbedTLS, CI-friendly |
| Language | C++17 | Owner asked for C++ |
| BLE | NimBLE (ESP-IDF built-in), central role only | Smallest footprint on C3 |
| Crypto | mbedTLS (ESP-IDF built-in): ECDH P-256, AES-GCM, SHA-256 | Already linked; hardware AES on C3 |
| UI | LVGL 9.x, partial draw buffer | Standard for GC9A01 boards; owner's listing advertises LVGL support |
| Display driver | `esp_lcd` panel API with GC9A01 driver (ESP-IDF component) | Native, DMA-capable |
| Touch driver | `esp_lcd_touch_cst816s` component (compatible with CST816D) | Native |
| Persistence | NVS | Built in |

If the builder finds ESP-IDF under PlatformIO too painful on this board,
falling back to plain ESP-IDF with `idf.py` is acceptable. Arduino-ESP32 is
not: its Bluedroid default and large binary leave too little room.

## Behaviour

### Screen layout (owner chose "A: everything at a glance")

A single fixed screen, dark background:

- **Outer ring:** battery state of charge, 0–100%, arc starting at 12 o'clock
  and sweeping clockwise. Green normally, amber below 20%, red below 10%.
  Grey when disconnected.
- **Top:** small label "BATTERY"; a small Bluetooth status dot above it
  (grey = scanning/connecting, blue = connected, blinking blue = bind window
  open).
- **Centre:** state of charge in large digits with a small "%".
- **Below centre:** time remaining, e.g. "4h 10m to empty" or "1h 05m to
  full". When idle (neither charging nor discharging): "—".
- **Lower middle:** two columns, "IN" with input watts in green and "OUT" with
  output watts in amber.
- **Bottom:** a pill reading "⏻ AC ON" (green) or "⏻ AC OFF" (grey). This is
  the AC control.

Values update as telemetry arrives (the S2000 pushes roughly every second
once subscribed). Numbers should not flicker: only redraw a label when its
text changes.

### Connection lifecycle

1. **Boot.** Show the layout with everything greyed and the ring empty. Read
   NVS for a saved S2000 address, client UUID and bind state.
2. **Scan.** Scan for an Anker SOLIX advertisement. If a saved address exists,
   prefer it; otherwise accept the first AS220 seen and save it.
3. **Connect and negotiate.** Open GATT, run the ECDH/AES-GCM negotiation.
4. **Bind if needed.**
   - *First run* (no bind recorded in NVS): run the registration handshake and
     show a full-screen prompt: "Press the power button on your S2000". Blink
     the Bluetooth dot. On success, save the bind state and return to the
     gauge. On timeout (60 s), show "Didn't pair. Tap to retry." and retry on
     tap.
   - *Bound elsewhere* (a bind is recorded, but telemetry does not start
     within 5 s of subscribing, meaning the owner has used the Anker app
     since): do **not** interrupt with a full-screen prompt. Show the gauge
     with greyed values and replace the time-remaining line with "Paired to
     phone · tap to re-pair". The Bluetooth dot is amber. Only when the user
     taps that line does the gauge send the bind request and show the
     power-button prompt. This is distinct from "lost link" below, so the
     owner can tell the two apart. The owner accepts that while the phone app
     holds the binding the gauge cannot show live data.
5. **Subscribe.** Send the telemetry subscribe. Update the screen as packets
   arrive.
6. **Loss.** If the link drops, or no telemetry arrives for 10 seconds, mark
   disconnected: grey ring, dim the last values, grey Bluetooth dot, and show
   "Searching…" in the time-remaining line. Go back to step 2 with exponential
   back-off from 1 s to 30 s.
7. **S2000 off or asleep.** Power stations stop advertising when switched off
   and may sleep when idle. If the gauge has been scanning for 2 minutes
   without seeing the S2000, change the line to "S2000 off or out of range"
   and keep scanning at the 30 s interval. The telemetry cadence and sleep
   behaviour are not confirmed for the S2000; the 10 s loss timeout and the
   2 minute threshold are compile-time constants to be tuned from serial logs
   on the owner's hardware.

### AC output control

- Long-press (hold ≥ 1 s) the AC pill. The pill fills progressively while held
  so the user sees the gesture registering. Release early cancels.
- On completion, show a confirm overlay: "Turn AC OFF?" (or ON) with two large
  buttons, "Yes" and "Cancel". The overlay auto-cancels after 8 s.
- On "Yes", send the command and show "Sending…" in the pill. Treat it as
  succeeded only when telemetry reports the new `ac_output` state. If
  telemetry has not confirmed within 5 s, show "No response" in the pill for
  3 s and revert to the reported state.
- Until the AC command has been verified on real hardware, the confirm overlay
  also shows a small line "AC command unverified on S2000". The builder flips
  a single compile-time flag to remove it once the owner has confirmed it
  works. The first real test must be done with nothing important plugged in;
  the firmware should log the exact bytes sent and the S2000's response over
  serial so a wrong guess can be diagnosed.

### Backlight and button

- Backlight full while connected and recently touched; after 60 s with no
  touch, dim to roughly 20%. Any touch or press of the GPIO 9 button restores
  full brightness. (Touches that only wake the screen must not count as the
  start of an AC long-press.)
- Long-pressing the GPIO 9 button for 5 s clears the saved S2000 address and
  bind state and reboots, as a factory-reset escape hatch.

### Serial logging

Log state transitions, decoded telemetry at INFO, and raw encrypted/decrypted
frames at DEBUG so protocol problems can be diagnosed over USB.

## Architecture

Three modules with narrow interfaces, so the protocol can be tested on a
laptop without hardware:

- **`solix/`** — protocol only, no ESP-IDF dependencies beyond mbedTLS (which
  can be built on the host). Frame encode/decode, TLV parsing, session
  crypto, bind/subscribe/control message builders, and a `Telemetry` struct.
  Unit-tested on the host with frames captured from SolixBLE's tests and the
  AS220 PR.
- **`ble/`** — NimBLE central: scan, connect, discover, write, notify. Hands
  raw bytes to `solix/` and sends what it returns. Owns the lifecycle state
  machine above.
- **`ui/`** — LVGL screen, driven by a `Telemetry` + `LinkState` snapshot.
  Emits one event: "user confirmed AC toggle to X".

A single FreeRTOS task runs LVGL; NimBLE runs on its own host task; they
exchange data through a mutex-guarded snapshot and a FreeRTOS queue for
commands.

## Development model

The owner has the board and the S2000; the builder does not. Iterations are:
builder produces firmware, owner flashes it over USB (PlatformIO upload) and
sends back the serial log. So the firmware must be diagnosable from its
serial output alone, and early milestones must each produce a log that
proves or disproves one protocol step (scan found S2000; negotiation
completed; bind confirmed; first telemetry decoded; AC command response).

If the inferred AC command does not work, the fallback is a BLE capture of
the Anker app toggling AC (Android "Bluetooth HCI snoop log", or iOS via
Apple's PacketLogger). Whether the owner can produce such a capture decides
whether AC control is a first-class milestone or stays behind the
compile-time flag indefinitely. See "Questions for the owner".

## Left to the builder

- Exact UUIDs, opcodes, constants and TLV field IDs: read from SolixBLE and
  PR #65 and record them in `solix/` with comments citing the source.
- The AC command bytes, clearly marked as inferred until verified.
- LVGL font sizes and exact pixel positions; the mockup
  (`.superpowers/brainstorm/*/content/layout.html`) is the visual reference.
- Whether the display needs a hardware reset line toggled at boot.
- Host-side test harness choice (plain CMake + Catch2/doctest, or PlatformIO
  native env).

## Owner decisions

- **AC control ships unverified.** The owner chose not to plan on a Bluetooth
  capture of the Anker app. The project is display-first: milestones 1–4
  (scan, negotiate, bind, telemetry) are the deliverable; AC control is built
  as designed but stays behind the "AC command unverified on S2000" flag until
  the owner confirms on real hardware that it works. If it does nothing or
  does the wrong thing, it is disabled in the UI and left as a known gap.
- **Binding takeover accepted.** Binding the gauge unpairs the Anker app and
  vice versa (see Behaviour, step 4).

## Open risks

1. **AC control may not work.** Mitigated by the confirm/verify/log design;
   worst case the gauge is display-only until the command is captured from
   the Anker app and the project updated.
2. **PR #65 may change before merge.** The maintainer asked for a rebase onto
   a packet-handling rewrite. Pin to the PR commit used and record its hash.
3. **RAM.** NimBLE + mbedTLS + LVGL on a C3 is tight. If it does not fit,
   shrink the LVGL buffer first, then drop LVGL for a lighter drawing layer.
4. **Firmware differences.** Anker ships firmware updates; a future S2000
   update could change the protocol. Out of scope to guard against.

## Sources

- SolixBLE S2000/AS220 pull request: https://github.com/flip-dots/SolixBLE/pull/65
- SolixBLE library: https://github.com/flip-dots/SolixBLE
- ESPHome C2000 Gen 2 port (reference for an ESP-IDF implementation of the same family): https://github.com/drosner/esphome-anker-solix
- Board pin map: https://homeding.github.io/boards/esp32c3/jczn-esp32-2424s012.htm
- Product listing manual (model names ESP32-2424S012N-I / C-I): AliExpress item 1005008617133459
