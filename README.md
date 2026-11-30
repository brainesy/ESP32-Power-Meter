# Solix S2000 BLE Gauge

A round desk gauge for an Anker Solix S2000 power station, running on a JCZN
ESP32-2424S012 board (ESP32-C3 with a 1.28" 240×240 round touch display). It
talks to the S2000 directly over Bluetooth Low Energy and shows battery %,
time remaining, input and output watts and the AC output state. A
tap on the AC pill, confirmed on screen, toggles AC output.

No Wi-Fi, no cloud, no Anker account.

- Design: `docs/superpowers/specs/2026-11-09-solix-s2000-ble-gauge-design.md`
- Plan: `docs/superpowers/plans/2026-11-09-solix-s2000-ble-gauge.md`
- Protocol attribution: `NOTICE.md` (ported from SolixBLE, MIT)

## Hardware

| Part | Detail |
|---|---|
| Board | JCZN ESP32-2424S012C (capacitive touch variant) |
| MCU | ESP32-C3-MINI-1U, 4 MB flash, no PSRAM |
| Display | GC9A01, SPI: SCLK 6, MOSI 7, CS 10, DC 2, backlight 3 |
| Touch | CST816D, I2C 0x15: SDA 4, SCL 5, INT 0, RST 1 |
| Button | GPIO 9 (side button) |
| Power | 5 V USB-C |

## Build and flash

PlatformIO with the ESP-IDF framework (not Arduino). The first build downloads
ESP-IDF 5.5 and the LVGL/LCD components and takes several minutes.

```bash
pio run -e esp32c3 -t upload -t monitor
```

Host unit tests (protocol, state machines, formatting):

```bash
pio test -e native
```

Last measured build: RAM 72268 B static, Flash 1221662 B.

## Before you start: the S2000 must be Bluetooth-only

The gauge only works while the S2000 is **not** set up on Wi-Fi.

- **On Wi-Fi** the S2000 accepts the gauge, then drops it about five seconds
  later and stops advertising. The screen shows "Searching...", or goes green
  briefly and then grey. Remove the Wi-Fi network from the S2000 in the Anker
  app to fix it. (The cost is remote access through the app.)
- **Bluetooth-only** the S2000 serves one client at a time: the gauge connects
  when the Anker app is not connected, and the app connects when the gauge is
  not. Whichever holds the link hides the S2000 from the other.

In the serial log the Wi-Fi case looks like this, repeating:

```
rx 0029: (undecryptable) 00a30101     <- notice from the S2000 (also seen as 4029)
negotiated; device serial ...
disconnected reason=531               <- the S2000 hung up
```

## First run and pairing

1. Switch Bluetooth fully off on every phone or tablet that has the Anker app
   (Airplane Mode is safest; closing the app is not enough). While a phone
   holds the connection the S2000 stops advertising and drops the gauge
   within seconds.
2. Power the gauge. It scans, connects, negotiates the encrypted session and
   shows **"Press the power button on your S2000"**.
3. Press the S2000's power button once. The gauge saves the binding and the
   live screen appears.

The S2000 only talks to one bound client. Pairing the gauge unpairs the phone
app. If you use the app again, the gauge shows **"Paired to phone • tap to
re-pair"**; tap that line and press the S2000's button again to take the
binding back.

## What the screen means

| Element | Meaning |
|---|---|
| Outer ring | Battery %. Green ≥ 20 %, amber 10–19 %, red < 10 %, grey when not live |
| Dot at top | Blue: live. Amber: paired to phone. Blinking: waiting for the button press |
| Big number | State of charge |
| Line under it | Time remaining in large type (white: to empty, green: to full), or a status that needs you: "Paired to phone • tap to re-pair", "Didn't pair. Tap to retry." |
| IN / OUT | Total input watts (AC + solar) and total output watts |
| AC pill | AC output state. Tap it to get the confirm screen |

While no power flows in or out there is no time remaining to show, so that line is hidden and the percentage sits lower, in the gap. This is how the screen starts. The line appears, and the percentage moves up, as soon as any power flows; they go back after 3 seconds at 0 W.

While the gauge is connecting (at start-up, or after the link drops) it shows
an animated connecting screen instead: ripple rings around a Bluetooth icon,
with a caption that follows progress ("Searching for S2000", "Connecting",
"Securing link", "Getting data", and "S2000 not found" after two minutes).

## AC output control

Tap the AC pill, then tap **Yes** on the confirm screen. The
command is inherited from the C1000 Gen 2 protocol and has been confirmed to
switch AC output on a real S2000.

The serial log shows `ac command sent`, then `ac command confirmed by
telemetry`, or `ac command: no response` if the S2000 did not act on it.

## Sleep

Thirty seconds after the last touch or button press the screen turns off and
the chip drops into light sleep. The Bluetooth link to the S2000 stays up at a
slower pace (a status poll once a minute), so the numbers are current as soon
as the screen comes back.

- Touch the screen or press the side button to wake it. The touch that wakes
  the screen does nothing else; taps are ignored for half a second after.
- It does not sleep while the pairing prompt or the AC confirm screen is up.
- With a computer attached over USB the gauge stays awake with the screen on.
  A charger does not count: the board cannot tell one from a battery, so it
  sleeps on a charger just as it does on a battery. To test sleep from a
  laptop, set `STAY_AWAKE_ON_USB_HOST` to `0` in `src/config.hpp`.

The timeout is `SLEEP_AFTER_MS` in `src/config.hpp`.

## Side button

- Short press: wakes the screen (see Sleep below).
- Hold 5 s: factory reset. Clears the saved S2000 address and pairing and reboots.

## Serial log milestones

Monitor at 115200 baud. Each milestone proves one layer works.

**M1 — boot and crypto**

```
solix-gauge boot, build ...
crypto selftest: PASS
client uuid xxxxxxxx-xxxx-4xxx-xxxx-xxxxxxxxxxxx, bound=0, addr=none
board init done
display init done (2x19200 byte buffers)
touch init done
nimble synced, own addr type 0
state Scanning
```

**M2 — Bluetooth, pairing and telemetry** (phone Bluetooth off)

```
found aa:bb:cc:dd:ee:ff type=0 rssi=-60 name='...'
state Connecting
gap connected handle=0
mtu=517 (status 0)
command chr handle N (write-no-rsp)
telemetry chr handle N
notifications enabled; connected
state Negotiating
state BindPrompt            <- press the S2000 power button now
bind saved
state Live
soc=72% chg=1 in=0W out=318W ac=1 tleft=41(0.1h) temp=26C
```

If `state Subscribing` is followed by `state BoundElsewhere`, the phone app
still holds the binding: switch its Bluetooth off and tap the status line on the
screen.

If negotiation stalls after the `0x4022` stage with no `0x4822` reply from
the device, the likely cause is the timestamp the gauge sends (build time plus
uptime, since the board has no clock). Report the log; that is a one-line fix.

**M3 — display and touch**

The dark gauge screen appears with "--" values while searching. Touching the
screen logs `touch x=... y=...` at debug level. Report if the image is rotated,
mirrored or has inverted colours.

**M4 — full gauge**

Live numbers refresh when a value changes (the gauge also polls every 5 s).
Tap the AC pill and confirm to switch AC output.

## Layout

```
src/solix/   protocol: framing, TLV, crypto, negotiation/bind session, telemetry
src/ble/     link lifecycle state machine (pure) and NimBLE central (device)
src/ui/      formatting helpers, AC gesture (pure), LVGL screen (device)
src/board/   SPI/I2C/backlight/button, GC9A01 + LVGL port, CST816 touch, sleep/wake
src/store/   NVS settings
test/        host unit tests (pio test -e native)
```
