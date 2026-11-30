# Solix S2000 Bluetooth Gauge

A round desk gauge for the Anker Solix S2000 power station. It runs on a small
[ESP32-C3 board](https://www.aliexpress.com/item/1005008617133459.html) with a 1.28" round touch display and talks to the S2000 directly
over Bluetooth Low Energy.

<p align="center">
  <img src="docs/images/gauge-screen.png" width="256" alt="The gauge screen: a green battery ring at 72%, 4h 06m remaining, 0 W in, 318 W out, and the AC pill showing AC ON">
</p>

<p align="center"><em>A rendering of the screen drawn from the firmware's layout, with example values.</em></p>

It shows:

- battery percentage, as a number and as a ring around the edge of the display
- time remaining, to empty or to full
- input and output watts
- AC output state, with a tap to switch it on or off

A swipe left opens a settings panel.

This is an unofficial project. It is not affiliated with or endorsed by Anker.
The protocol is ported from [SolixBLE](https://github.com/flip-dots/SolixBLE);
see [Credits](#credits).

## Contents

- [Hardware](#hardware)
- [Before you start: the S2000 must be Bluetooth-only](#before-you-start-the-s2000-must-be-bluetooth-only)
- [Build and flash](#build-and-flash)
- [First run and pairing](#first-run-and-pairing)
- [The screen](#the-screen)
- [AC output control](#ac-output-control)
- [Settings panel](#settings-panel)
- [Sleep](#sleep)
- [Side button](#side-button)
- [Troubleshooting](#troubleshooting)
- [Build-time settings](#build-time-settings)
- [How it works](#how-it-works)
- [Project layout](#project-layout)
- [Credits](#credits)
- [Licence](#licence)

## Hardware

| Part | Detail |
|---|---|
| Board | [JCZN ESP32-2424S012C](https://www.aliexpress.com/item/1005008617133459.html) (the capacitive touch variant) |
| MCU | ESP32-C3-MINI-1U, 4 MB flash, no PSRAM |
| Display | GC9A01, 240×240 round, SPI: SCLK 6, MOSI 7, CS 10, DC 2, backlight 3 |
| Touch | CST816D, I2C address 0x15: SDA 4, SCL 5, INT 0, RST 1 |
| Button | GPIO 9 (side button, active low) |
| Power | 5 V USB-C |

Tested against an S2000 (Anker model AS220) with comms module firmware
v0.3.3.0 and MCU firmware v1.0.3.7.

## Before you start: the S2000 must be Bluetooth-only

The gauge only works while the S2000 is **not** set up on Wi-Fi.

- **On Wi-Fi** the S2000 accepts the gauge, drops it about five seconds later
  and stops advertising. The gauge connects briefly, then goes back to
  searching. Remove the Wi-Fi network from the S2000 in the Anker app to fix
  it. The cost is remote access through the app.
- **Bluetooth-only** the S2000 serves one client at a time. The gauge connects
  when the Anker app is not connected, and the app connects when the gauge is
  not. Whichever holds the link hides the S2000 from the other.

## Build and flash

The firmware is C++ on ESP-IDF 5.5, built with
[PlatformIO](https://platformio.org/) (the ESP-IDF framework, not Arduino). It
uses NimBLE for Bluetooth, LVGL 9 for the display and mbedTLS for the
encryption.

Build, flash and open the serial monitor:

```bash
pio run -e esp32c3 -t upload -t monitor
```

The first build downloads ESP-IDF and the LVGL and display components, and
takes several minutes.

Run the host unit tests (protocol, state machines, formatting; 174 tests, no
hardware needed):

```bash
pio test -e native
```

Two things to know when changing the build:

- After editing `sdkconfig.defaults`, delete `sdkconfig.esp32c3` so the
  defaults are applied again.
- Opening the serial port resets the board.

Last measured build: 72,692 bytes of static RAM and 1,242,264 bytes of flash
(39.5% of the app partition).

## First run and pairing

1. Make sure nothing else is connected to the S2000. Switch Bluetooth off on
   every phone or tablet that has the Anker app; closing the app is not
   enough. On an iPhone, Airplane Mode can leave Bluetooth on, so check
   Settings > Bluetooth.
2. Power the gauge. It shows an animated connecting screen while it searches,
   connects and sets up the encrypted session.
3. When it shows **"Press the power button on your S2000"**, press the
   S2000's power button once. You have 60 seconds.
4. The gauge saves the pairing and the live screen appears. It reconnects on
   its own from then on.

If the S2000 reports that it is paired to another client, the gauge shows
**"Paired to phone • tap to re-pair"**. Tap that line and press the S2000's
power button again.

## The screen

| Element | Meaning |
|---|---|
| Outer ring | Battery level. Green at 20% and above, amber from 10% to 19%, red below 10%, grey when not live |
| Dot at top | Blue: live. Amber: paired to another client. Blinking: waiting for the button press |
| Big number | Battery percentage |
| Line under it | Time remaining in large type: white for time to empty, green for time to full. Also used for a status that needs you, such as "Didn't pair. Tap to retry." |
| IN / OUT | Total input watts (AC plus solar) and total output watts |
| AC pill | AC output state. Green when on. Tap it to switch |

**With no power flowing** in or out there is no time remaining to show. That
line is hidden and the percentage sits lower, in the gap. This is how the
screen starts. The line appears, and the percentage moves up, as soon as any
power flows. They go back after 3 seconds at 0 W.

**While connecting** (at start-up, or after the link drops) the gauge shows
ripple rings around a Bluetooth icon, with a caption that follows progress:
"Searching for S2000", "Connecting", "Securing link", "Getting data", and
"S2000 not found" after two minutes of searching.

## AC output control

Tap the AC pill, then tap **Yes** on the confirm screen. The confirm screen
closes on its own after 8 seconds if you do nothing.

The pill shows "Sending..." until the S2000 reports the new state, or "No
response" if it did not act within 5 seconds.

## Settings panel

Swipe left anywhere on the screen to slide the settings panel in. Swipe right
to go back.

| Setting | Default | What it does |
|---|---|---|
| Sleep | On | When on, the screen turns off 30 seconds after the last interaction. When off, the screen stays on |

The setting is saved and survives a power cycle. A factory reset puts it back
to its default.

The panel does not open over the AC confirm screen or the pairing prompt, and
if the gauge goes to sleep with the panel open it wakes on the main screen.

## Sleep

Thirty seconds after the last touch or button press the screen turns off and
the chip drops into light sleep. The Bluetooth link to the S2000 stays up at a
slower pace, with a status request once a minute, so the numbers are current
as soon as the screen comes back.

- Touch the screen or press the side button to wake it. The touch that wakes
  the screen does nothing else, and taps are ignored for half a second after.
- Waking by touch can take up to a fifth of a second. The touch controller's
  interrupt line does not fire on this board, so the gauge checks for a touch
  every 200 ms while asleep.
- It does not sleep while the pairing prompt or the AC confirm screen is up,
  or when Sleep is switched off in the [settings panel](#settings-panel).
- With a computer attached over USB the gauge stays awake with the screen on.
  A charger does not count: the board cannot tell a charger from a battery, so
  it sleeps on either.

In a test on a USB charger the chip spent 97 of 105 screen-off seconds in
light sleep (about 92%). The current draw has not been measured.

After a run that slept, the next boot logs the totals:

```
last run that slept: 1 wakes, screen off 105 s, chip in light sleep 97 s
```

## Side button

- **Short press:** wakes the screen.
- **Hold for 5 seconds:** factory reset. Clears the saved S2000 address,
  pairing and settings, then reboots.

## Troubleshooting

Check these before suspecting the firmware.

| Symptom | Likely cause | Fix |
|---|---|---|
| Stuck on "Searching for S2000" | Another device holds the S2000's Bluetooth link, usually the Anker app | Switch Bluetooth off on every device that has the app |
| Connects, goes live, then drops back to searching within seconds | The S2000 is set up on Wi-Fi | Remove the Wi-Fi network from the S2000 in the Anker app |
| "S2000 not found" | S2000 is off, out of range, or its Bluetooth is off | Switch it on and bring it closer. The gauge keeps looking |
| "Paired to phone • tap to re-pair" | The S2000 reports a different paired client | Tap the line, then press the S2000's power button |
| "Didn't pair. Tap to retry." | The power button was not pressed within 60 seconds | Tap the line and try again |
| Screen stays on when plugged into a computer | Intended: a USB host keeps it awake | Use a charger, or set `STAY_AWAKE_ON_USB_HOST` to `0` |

To restart the S2000's wireless module, toggle its IoT setting: hold the AC
button and triple-press the main power button.

### Serial log

Monitor at 115200 baud. A healthy start looks like this:

```
solix-gauge boot, build ...
crypto selftest: PASS
state Scanning
found aa:bb:cc:dd:ee:ff type=0 rssi=-60 name='SOLIX S2000'
state Connecting
state Negotiating
state BindPrompt            <- first run only: press the S2000 power button
bind saved
state Live
soc=72% chg=1 in=0W out=318W ac=1 tleft=41(0.1h) temp=26C
```

When the S2000 is on Wi-Fi, this repeats instead:

```
rx 0029: (undecryptable) 00a30101     <- notice from the S2000
disconnected reason=531               <- the S2000 hung up
```

Three flags in `src/config.hpp` add detail: `LOG_BLE_PACKETS` (every packet,
in hex), `LOG_ALL_ADVERTS` (every advertisement heard while scanning) and
`DIAG_MODULE_QUERY` (asks the S2000's comms module for its firmware versions
and pairing state).

## Build-time settings

These are compiled in, unlike the on-screen [settings panel](#settings-panel).
All are in `src/config.hpp`.

| Setting | Default | What it does |
|---|---|---|
| `SLEEP_AFTER_MS` | 30 s | Time from the last interaction to screen off |
| `STAY_AWAKE_ON_USB_HOST` | 1 | Keep the screen on while a computer is attached |
| `SLEEP_POLL_INPUT_MS` | 200 ms | How often a sleeping gauge checks for a touch. Higher saves power and slows waking |
| `SLEEP_POLL_MS` | 60 s | How often a sleeping gauge asks the S2000 for its status |
| `LIVE_POLL_MS` | 5 s | The same, while the screen is on |
| `IDLE_VIEW_AFTER_MS` | 3 s | Time at 0 W before the time line is hidden again |
| `AC_CONFIRM_TIMEOUT_MS` | 8 s | How long the AC confirm screen waits |
| `FACTORY_RESET_HOLD_MS` | 5 s | How long to hold the side button for a factory reset |

The pin assignments are at the top of the same file.

## How it works

The S2000 exposes one Bluetooth service with a command characteristic and a
notify characteristic. Every message is a framed packet, and after an initial
exchange everything is encrypted with AES-128-GCM under a key agreed by ECDH
on P-256.

1. **Find:** the gauge scans for the S2000's advertisement and remembers its
   address after the first connection.
2. **Negotiate:** a fixed sequence of request and reply pairs sets up the
   session key.
3. **Pair:** on first use the S2000 wants its power button pressed to accept
   the new client. The gauge stores a client ID so it is recognised afterwards.
4. **Subscribe:** the gauge asks for status. The S2000 only sends updates when
   a value changes, so the gauge also asks again every 5 seconds and treats 30
   seconds of silence as a lost link.
5. **Control:** switching AC output is one more encrypted command, confirmed
   by the next status update.

Two points that cost time to find and may help anyone porting this:

- NimBLE drops incoming notifications unless the peripheral role and GATT
  server are compiled in, even for a central-only device. `sdkconfig.defaults`
  enables both for that reason.
- The S2000 will not hold a Bluetooth client while it is on Wi-Fi.

The protocol code in `src/solix/` and the state machines have no hardware
dependencies and are covered by the host tests.

## Project layout

```
src/solix/   protocol: framing, TLV, crypto, negotiation and pairing session, telemetry
src/ble/     link state machine (pure) and NimBLE central (device)
src/ui/      formatting helpers, AC gesture (pure), LVGL screen (device)
src/board/   SPI, I2C, backlight, button, display and touch drivers, sleep and wake
src/store/   settings saved in flash (NVS)
test/        host unit tests
docs/        original design and implementation plan
```

## Credits

The S2000 Bluetooth protocol in `src/solix/` is a C++ port of the Python
reference in [SolixBLE](https://github.com/flip-dots/SolixBLE) by Harvey
Lelliott, with S2000 support contributed by moorecp in
[pull request 65](https://github.com/flip-dots/SolixBLE/pull/65). SolixBLE is
MIT licensed. Details are in [NOTICE.md](NOTICE.md).

## Licence

MIT. See [LICENSE](LICENSE).
