# Solix S2000 Bluetooth Gauge

A desk gauge for the Anker Solix S2000 power station. It talks to the S2000
directly over Bluetooth Low Energy and runs on any of three boards:

- a small [ESP32-C3 board](https://www.aliexpress.com/item/1005008617133459.html)
  with a 1.28" round touch display
- the Waveshare ESP32-S3-Touch-LCD-4.3, with a 4.3" 800×480 touch display
- the [Waveshare ESP32-S3-Touch-AMOLED-2.41](https://www.waveshare.com/esp32-s3-touch-amoled-2.41.htm),
  with a 2.41" 600×450 AMOLED touch display

The two larger boards also show the time of day, a full-screen clock, a list
of everything the S2000 reports, and a second gauge for a Victron SmartShunt
on another battery. The AMOLED board also has a levelling screen for a
caravan.

<p align="center">
  <img src="docs/images/gauge-screen.png" width="256" alt="The gauge screen: a green battery ring at 72%, 4h 06m remaining, 0 W in, 318 W out, and the AC pill showing AC ON">
</p>

<p align="center"><em>A rendering of the round screen drawn from the firmware's layout, with example values.</em></p>

It shows:

- battery percentage, as a number and as a ring around the edge of the display
- time remaining, to empty or to full
- input and output watts
- AC output state, with a tap to switch it on or off

A settings panel is a swipe left away on the round board, or behind the cog
on the larger boards.

This is an unofficial project. It is not affiliated with or endorsed by Anker.
The protocol is ported from [SolixBLE](https://github.com/flip-dots/SolixBLE);
see [Credits](#credits).

## Contents

- [Hardware](#hardware)
- [Before you start: the S2000 must be Bluetooth-only](#before-you-start-the-s2000-must-be-bluetooth-only)
- [Build and flash](#build-and-flash)
- [First run and pairing](#first-run-and-pairing)
- [The screen](#the-screen)
- [The larger boards](#the-larger-boards)
- [SmartShunt](#smartshunt)
- [Levelling](#levelling)
- [Clock from an iPhone](#clock-from-an-iphone)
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

The second board:

| Part | Detail |
|---|---|
| Board | Waveshare ESP32-S3-Touch-LCD-4.3 (the plain version, without a clock chip) |
| MCU | ESP32-S3-WROOM-1, 16 MB flash, 8 MB PSRAM |
| Display | 800×480 RGB panel, 16 data lines, backlight on or off only |
| Touch | GT911, I2C address 0x5D: SDA 8, SCL 9, INT 4 |
| I/O expander | CH422G on the same I2C bus: touch reset, backlight, LCD reset |
| Button | None |
| Power | 5 V USB-C. Flash and monitor through the port marked UART |

The third board:

| Part | Detail |
|---|---|
| Board | Waveshare ESP32-S3-Touch-AMOLED-2.41, revision 2 |
| MCU | ESP32-S3R8, 16 MB flash, 8 MB PSRAM |
| Display | RM690B0 AMOLED, 600×450, QSPI: CS 9, CLK 10, D0 to D3 on 11 to 14 |
| Touch | FT6336, I2C address 0x38: SDA 47, SCL 48, INT 3 |
| I/O expander | TCA9554 at 0x20 on the same I2C bus: display reset, touch reset |
| Button | None used |
| Power | 5 V USB-C, which is also the port for flashing and the serial log |

The board also carries a QMI8658 motion sensor (I2C address 0x6B), which the
[levelling screen](#levelling) uses, and a clock chip and a battery connector,
which the firmware does not use.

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

For the Waveshare 4.3" board, use the `waveshare43` environment:

```bash
pio run -e waveshare43 -t upload -t monitor
```

For the AMOLED board, use `amoled241`:

```bash
pio run -e amoled241 -t upload -t monitor
```

The first build downloads ESP-IDF and the LVGL and display components, and
takes several minutes.

Run the host unit tests (protocol, state machines, formatting, tilt; 193 tests, no
hardware needed):

```bash
pio test -e native
```

Two things to know when changing the build:

- After editing `sdkconfig.defaults`, delete `sdkconfig.esp32c3`,
  `sdkconfig.waveshare43` and `sdkconfig.amoled241` so the defaults are
  applied again. Settings for the two larger boards alone are in
  `sdkconfig.defaults.esp32s3`.
- Opening the serial port resets the round board.

Last measured builds:

| Board | Static RAM | Flash | Share of app partition |
|---|---|---|---|
| Round (`esp32c3`) | 74,068 bytes | 1,259,768 bytes | 40.0% |
| Waveshare 4.3" (`waveshare43`) | 37,448 bytes | 1,572,899 bytes | 50.0% |
| AMOLED (`amoled241`) | 39,300 bytes | 1,594,827 bytes | 50.7% |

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
| Outer ring | Battery level. Its colour shows which way power is going: green when more is coming in than going out, amber when more is going out, blue when the two are equal, grey when not live |
| Big number | Battery percentage |
| Line under it | Time remaining in large type: amber for time to empty, green for time to full. Also used for a status that needs you, such as "Didn't pair. Tap to retry." |
| IN / OUT | Total input watts (AC plus solar) and total output watts |
| AC pill | AC output state. Green when on. Tap it to switch |

**When the battery is neither charging nor discharging** there is no time
remaining to show. That covers no power flowing at all, and pass-through,
where the input matches the output. The line is hidden and the percentage sits
lower, in the gap. This is how the screen starts. The line appears, and the
percentage moves up, as soon as the battery starts to charge or discharge,
and they go back as soon as it stops.

**While connecting** (at start-up, or after the link drops) the gauge shows
ripple rings around a Bluetooth icon, with a caption that follows progress:
"Searching for S2000", "Connecting", "Securing link", "Getting data", and
"S2000 not found" after two minutes of searching.

## The larger boards

On the Waveshare 4.3" and AMOLED boards the gauge is the same, drawn at twice
the size in the middle of the screen. The differences:

- **Settings:** tap the cog in the top right corner to show the settings, and
  the cross in the same place to close them.
- **Clock:** the time of day is in the top left corner once an iPhone has
  supplied it. See [Clock from an iPhone](#clock-from-an-iphone).
- **Temperature:** the S2000's temperature is in the bottom right corner, in
  °C, while the gauge is live.
- **Icon:** a small power station in the bottom left corner marks this as the
  S2000's gauge. The SmartShunt's gauge has a caravan there.
- **No button:** touch is the only way to wake the screen, and there is no
  factory reset.
- **Sleep:** the screen is switched off completely while asleep, and comes
  back about a fifth of a second after a touch.

Swipes move between the screens:

| From the S2000 gauge | Shows | To come back |
|---|---|---|
| Swipe left | [Clock screen](#clock-screen) | Swipe right |
| Swipe right | [SmartShunt](#smartshunt) gauge | Swipe left |
| Swipe right twice | [Levelling](#levelling), on the AMOLED board | Swipe left |
| Swipe up | Everything the S2000 reports | Swipe down |

The two lists of readings are side by side as well: swipe right on the
S2000's list for the SmartShunt's, and left to come back. A swipe down from
either returns to that battery's gauge.

### S2000 readings

Swipe up on the S2000 gauge for a list of what the S2000 reports:

| Reading | Meaning |
|---|---|
| Battery | Battery percentage |
| Health | Battery health, as a percentage |
| Temperature | The S2000's temperature in °C |
| Remaining | Time to full (green) or to empty (amber) |
| Charge limits | The lowest and highest battery percentages the S2000 is set to use |
| Mains input | Whether AC input is plugged in |
| AC in, Solar in, Total in | Input watts |
| AC out, USB out, Total out | Output watts. A switched-off output shows "Off" |

The top line says whether the battery is charging, discharging or idle. A
reading the S2000 has not sent shows as "--".

The health, charge limits, mains and USB readings come from the SolixBLE field
layout and have not been checked against the Anker app.

The 4.3" panel's backlight can only be on or off. The AMOLED panel runs at 60%
brightness, set by `BRIGHTNESS` in `src/board/amoled_display.cpp`.

## SmartShunt

The larger boards can also show a battery monitored by a Victron SmartShunt,
such as a caravan's house battery. The S2000 is not involved.

Swipe right on the S2000 gauge for the SmartShunt's gauge. It has the same
layout:

- a ring and a number for the state of charge
- time to empty under the number while the battery is discharging
- IN and OUT watts. The shunt reports one figure for power, so charging shows
  under IN, discharging under OUT, and the other reads 0 W
- the battery voltage at the bottom of the ring
- the ring is green when charging, amber when discharging, blue when idle and
  grey without a reading

Swipe up on that gauge for the full list, laid out like the S2000's. Swipe
down to go back.

| Reading | Meaning |
|---|---|
| Battery | State of charge as a percentage, to 0.1% |
| Voltage | Battery voltage |
| Consumed | Amp-hours drawn since the battery was last full |
| Remaining | Time to empty while discharging |
| Aux input | The shunt's second input, if it is set up in VictronConnect: a starter battery's voltage, a midpoint voltage or a temperature. The name changes to match |
| Alarm | "None", or the reason in amber. Alarms are set up in VictronConnect |
| Current in, Power in | Charging current and watts, in green |
| Current out, Power out | Discharging current and watts, in amber |
| Signal | Bluetooth signal strength in dBm; closer to zero is stronger |

The top line is headed "Caravan" and says whether the battery is charging,
discharging or idle. The aux input and alarm readings follow Victron's published layout and have not
been seen in use on a real shunt.

### Setting it up

The gauge does not connect to the shunt and does not use its PIN. It listens
to the readings the shunt broadcasts about once a second (Victron calls this
Instant readout). They are encrypted, so the gauge needs the shunt's key:

1. In VictronConnect, open the SmartShunt, then the cog, the three dots and
   **Product info**.
2. Under **Instant readout via Bluetooth**, switch it on if it is off, and tap
   **Show** beside "Encryption data".
3. Copy `src/secrets.example.hpp` to `src/secrets.hpp` and put the 32-digit
   key between the quotes.
4. Build and flash.

`src/secrets.hpp` is ignored by git. Without a key the gauge finds the shunt
but cannot read it. It is written for one shunt: it does not tell two Victron
battery monitors in range apart by address.

Because nothing connects to the shunt, VictronConnect keeps working at the
same time. The gauge only listens while its screen is on.

A message in the bottom right corner says why there are no readings:

| Message | Meaning |
|---|---|
| Searching | No Victron battery monitor heard since the gauge started |
| Found: key needed | A shunt is in range but no key is built in |
| Key does not match | The key is for a different device |
| No signal | No reading for 30 seconds |

Tested with a SmartShunt that reports model 0xC038.

## Levelling

The AMOLED board only. Swipe right from the SmartShunt gauge (twice from the
S2000 gauge) to see how far a caravan is from level. Swipe left to go back.

- **Pitch**, front to back, is on the left with a side view of a caravan.
  **Roll**, side to side, is on the right with a view from behind.
- Each shows the angle in degrees and which end is high: "Front high", "Rear
  high", "Left high" or "Right high". The number is green within 0.2° of
  level and amber beyond.
- The drawings tilt the same way as the van, at three times the real angle so
  that small angles show.
- The screen stays on while levelling is showing.

The board can lie flat with its screen up, or stand on its base. Either way
the screen's right-hand edge must point at the front of the van, which puts a
standing board's screen facing the van's right side. The top right corner
says "Lying flat" or "Standing"; the gauge works out which from the sensor.

**Setting level.** The surface the board sits on will not be exactly square to
the van. With the van level, hold **Hold to set level** for about half a
second. The reading at that moment becomes zero and "Saved" shows for two
seconds.

- Each position keeps its own zero, so set it once lying flat and once
  standing if you use both. "Not set" in the top left corner means the
  current position has none.
- The zero is kept across restarts.
- Set it again if the board moves to a different surface.
- There is no undo. A zero set while the van was not level is corrected by
  levelling the van and setting it again.

Without a zero the screen shows the board's own angle from true level.

The angle comes from the motion sensor's accelerometer, which is switched on
only while this screen is showing. It reads gravity, so the numbers jump while
the van is moving or being jacked and settle when it is still. The accuracy
has not been checked against a spirit level.

## Clock from an iPhone

The larger boards get the time from a paired iPhone over Bluetooth and count
from there. The 4.3" board has no clock chip, and the AMOLED board's is not
used. The round board has no clock.

To pair:

1. Restart the gauge. An unpaired gauge can be found for five minutes after
   it starts.
2. On the iPhone, open Settings > Bluetooth and wait for **Solix Gauge** under
   Other Devices.
3. Tap it and accept the pairing request. The time appears a few seconds
   later.

After that it looks after itself:

- The phone reconnects whenever it is in range, locked or not. The gauge
  reads the time on connecting and again every hour.
- The link stays up in between, at a slow pace (the radio wakes about twice a
  second) so the chip can still sleep. On the phone, Solix Gauge shows as
  connected.
- At start-up, and whenever the link is lost, the gauge advertises for a
  minute. If the phone does not answer it goes quiet and tries again in an
  hour. The clock carries on from its own count in the meantime.
- After a restart with no phone nearby the clock is blank, and the gauge
  looks for the phone every five minutes until it has the time.
- The pairing is kept across restarts.

iOS lists it as an input device. An iPhone only shows a few kinds of accessory
in Settings and only reconnects by itself to ones that offer something it
uses, so the gauge presents a single media key (mute) that it never presses.
It also has to stay connected: an iPhone does not come back by itself to an
accessory that hung up on purpose.

If you choose Forget This Device on the phone, restart the gauge before
pairing again.

This link is separate from the one to the S2000 and does not disturb it.

### Clock screen

Swipe left on the gauge to show the time in large digits across the whole
screen. Swipe right to go back to the gauge.

- The S2000's battery percentage is in the top left corner. While the battery
  is discharging, an hourglass and the time until it is empty follow it.
- A **Night** switch in the bottom left chooses between two modes. Day mode uses
  the gauge's normal colours. Night mode is for a dark room: a black screen
  with the time in a dim red. The choice is saved.
- Night mode dims with colour alone. On the 4.3" board the backlight can only
  be on or off, and a black screen still lets a little of it through. On the
  AMOLED board black pixels are unlit, but the brightness setting is not
  lowered.
- The gauge does not go to sleep while the clock screen is showing.
- Until an iPhone has supplied the time, the screen says it is waiting for the
  phone.
- If the S2000 asks for its power button to be pressed, the gauge comes back
  by itself.

## AC output control

Tap the AC pill. It turns amber and asks "Turn off?" (or "Turn on?"); tap it
again to confirm. Touching anywhere else cancels, and the question goes away
on its own after 5 seconds.

The pill shows "Sending..." until the S2000 reports the new state, or "No
response" if it did not act within 5 seconds.

## Settings panel

On the round board, swipe left anywhere on the screen to slide the settings
panel in, and swipe right to go back. On the larger boards, tap the cog in
the top right corner, and the cross to close. The cog is on both the S2000
and SmartShunt gauges.

| Setting | Default | What it does |
|---|---|---|
| Sleep | On | When on, the screen turns off 30 seconds after the last interaction. When off, the screen stays on |

The setting is saved and survives a power cycle. A factory reset puts it back
to its default.

The panel does not open while the AC pill is asking or over the pairing prompt, and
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
- It does not sleep while the pairing prompt is up or the AC pill is asking,
  or when Sleep is switched off in the [settings panel](#settings-panel).
- With a computer attached over USB the round gauge and the AMOLED board stay
  awake with the screen on. The Waveshare 4.3" board sleeps when connected through its UART
  port.
  A charger does not count: the board cannot tell a charger from a battery, so
  it sleeps on either.

In a test on a USB charger the chip spent 97 of 105 screen-off seconds in
light sleep (about 92%). On the Waveshare 4.3" board, with the link to the
phone up, it was 69 of 84 seconds (about 82%); a test before the phone clock
was added measured about 94%. Sleep has not been measured on the AMOLED
board, and the current draw has not been measured on any of them.

The gauge does not listen for the SmartShunt while asleep.

After a run that slept, the next boot logs the totals:

```
last run that slept: 1 wakes, screen off 105 s, chip in light sleep 97 s
```

## Side button

The round board only.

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
| No clock on the larger boards | No iPhone has been paired, or the gauge started with the phone out of range | Pair it (see [Clock from an iPhone](#clock-from-an-iphone)), or wait: it looks again every five minutes until it has the time |
| Solix Gauge is not listed on the iPhone | The gauge is between its advertising windows, or the phone still holds an old pairing | Restart the gauge. If Solix Gauge is under My Devices, forget it first. Turning the phone's Bluetooth off and on refreshes the list |
| SmartShunt gauge shows "Found: key needed" or "Key does not match" | The shunt's encryption key is missing or wrong | See [Setting it up](#setting-it-up) |
| SmartShunt gauge shows "Searching" or "No signal" | The shunt is out of range, or Instant readout is switched off | Bring the gauge closer, and check Instant readout in VictronConnect's Product info |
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

On the larger boards the SmartShunt adds lines like these, with a reading
logged at most once a minute:

```
shunt: SmartShunt encryption key: built in
shunt: heard a Victron battery monitor: aa:bb:cc:dd:ee:ff model 0xc038 rssi -71
shunt: reading: 100.0%, 12.25 V, 0.00 A, 0 W, consumed 0.0 Ah, remaining --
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
| `AC_CONFIRM_TIMEOUT_MS` | 5 s | How long the AC pill waits for the second tap |
| `FACTORY_RESET_HOLD_MS` | 5 s | How long to hold the side button for a factory reset |

The pin assignments for all three boards are at the top of the same file.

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

The SmartShunt is separate. While the screen is on, the gauge keeps a passive
scan running alongside its link to the S2000 and picks out Victron's
manufacturer data from the shunt's advertisements. Each one carries a counter
and a payload encrypted with AES-128 in counter mode under the shunt's key;
the layout is in Victron's published "Extra manufacturer data" document.

Points that cost time to find and may help anyone porting this:

- NimBLE drops incoming notifications unless the peripheral role and GATT
  server are compiled in, even for a central-only device. `sdkconfig.defaults`
  enables both for that reason.
- The S2000 will not hold a Bluetooth client while it is on Wi-Fi.
- The Waveshare 4.3" panel's pixels are about 6% wider than they are tall. The
  firmware draws on a canvas of square pixels and squeezes it into the panel's
  800 columns, so circles stay round.
- The AMOLED panel is 600×450, a little small for the wide layout. The
  firmware draws on a 640×480 canvas and shrinks it by 15/16 on the way to
  the panel.

The protocol code in `src/solix/` and the state machines have no hardware
dependencies and are covered by the host tests.

## Project layout

```
src/solix/   protocol: framing, TLV, crypto, negotiation and pairing session, telemetry
src/ble/     link state machine (pure), NimBLE central, time from a paired phone
src/victron/ SmartShunt: broadcast decoding (pure) and the key, decryption and state (device)
src/level/   levelling: pitch and roll from the direction of up (pure)
src/ui/      formatting helpers, AC gesture (pure), LVGL screen (device)
src/board/   display, touch, backlight, button, sleep and wake; ws43_* files are the
             Waveshare 4.3" board and amoled_* the AMOLED board
src/fonts/   the large font sizes the wide layout and clock screen need
src/secrets.example.hpp  template for the SmartShunt key
src/store/   settings saved in flash (NVS)
src/clock.*  time of day
test/        host unit tests
tools/       font generator, serial log recorder
docs/        original design and implementation plan
```

## Credits

The S2000 Bluetooth protocol in `src/solix/` is a C++ port of the Python
reference in [SolixBLE](https://github.com/flip-dots/SolixBLE) by Harvey
Lelliott, with S2000 support contributed by moorecp in
[pull request 65](https://github.com/flip-dots/SolixBLE/pull/65). SolixBLE is
MIT licensed. Details are in [NOTICE.md](NOTICE.md).

The SmartShunt decoding follows Victron Energy's published description of its
Bluetooth advertising data. This project is not affiliated with or endorsed
by Victron.

## Licence

MIT. See [LICENSE](LICENSE).
