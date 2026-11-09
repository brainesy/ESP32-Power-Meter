# Solix S2000 BLE Gauge

A round desk gauge for an Anker Solix S2000 power station, running on a JCZN
ESP32-2424S012 board (ESP32-C3 with a 1.28" 240×240 round touch display). It
talks to the S2000 directly over Bluetooth Low Energy and shows battery %,
time remaining, input and output watts and the AC output state. A guarded
long-press toggles AC output.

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

Last measured build: RAM 69156 B static, Flash 1158104 B.

## First run and pairing

1. Close the Anker app on your phone (it holds the S2000's single Bluetooth
   binding).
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
| Dot at top | Grey: searching. Blue: live. Amber: paired to phone. Blinking: waiting for the button press |
| Big number | State of charge |
| Line under it | Time to empty / to full, or a status: "Searching...", "S2000 off or out of range", "Didn't pair. Tap to retry." |
| IN / OUT | Total input watts (AC + solar) and total output watts |
| AC pill | AC output state. Hold 1 s to get the confirm screen |

Values dim when the link is down; the last known numbers stay on screen.

## AC output control (unverified)

The AC on/off command is inherited from the C1000 Gen 2 protocol and has
**not been confirmed on an S2000**. The confirm screen says so. To test it:

1. Plug nothing important into the AC outlets.
2. Hold the AC pill for one second, tap **Yes**.
3. Watch the serial log for `ac command sent`, then either
   `ac command confirmed by telemetry` (it works) or `ac command: no response`.

If it works, set `AC_COMMAND_VERIFIED` to `1` in `src/config.hpp` to remove
the warning line. If it does nothing or does the wrong thing, leave it at `0`
and report what happened; the gauge stays useful as a display.

## Side button

- Short press: wakes the backlight (it dims to 20 % after 60 s idle).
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

**M2 — Bluetooth, pairing and telemetry** (Anker app closed)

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
still holds the binding: force-quit it and tap the status line on the screen.

If negotiation stalls after the `0x4022` stage with no `0x4822` reply from
the device, the likely cause is the timestamp the gauge sends (build time plus
uptime, since the board has no clock). Report the log; that is a one-line fix.

**M3 — display and touch**

The dark gauge screen appears with "--" values while searching. Touching the
screen logs `touch x=... y=...` at debug level. Report if the image is rotated,
mirrored or has inverted colours.

**M4 — full gauge**

Live numbers update once a second. Hold the AC pill, confirm, and report the
`ac command ...` log lines as described above.

## Layout

```
src/solix/   protocol: framing, TLV, crypto, negotiation/bind session, telemetry
src/ble/     link lifecycle state machine (pure) and NimBLE central (device)
src/ui/      formatting helpers, AC gesture (pure), LVGL screen (device)
src/board/   SPI/I2C/backlight/button, GC9A01 + LVGL port, CST816 touch
src/store/   NVS settings
test/        host unit tests (pio test -e native)
```
