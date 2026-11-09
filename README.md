# Solix S2000 BLE Gauge

Round desk gauge for an Anker Solix S2000 on a JCZN ESP32-2424S012 board.
Bluetooth only: no Wi-Fi, no cloud, no Anker account.

Design: `docs/superpowers/specs/2026-11-09-solix-s2000-ble-gauge-design.md`

## Build and flash

```bash
pio run -e esp32c3 -t upload -t monitor
```

Host tests:

```bash
pio test -e native
```
