# Third-party notices

## SolixBLE (MIT)

The Anker Solix S2000 (AS220) Bluetooth protocol implemented in `src/solix/`
is a C++ port of the Python reference in **SolixBLE** by Harvey Lelliott
(flip-dots), with S2000 support contributed by moorecp in pull request #65.

- https://github.com/flip-dots/SolixBLE
- https://github.com/flip-dots/SolixBLE/pull/65
- Pinned commit: `7a1780b287c20846371318773e130a0001e98053`
  (`moorecp/SolixBLE`, branch `add-as220-s2000`)

SolixBLE is distributed under the MIT License. Copyright (c) Harvey Lelliott.

## victron-lorable-remote (MIT)

The messages and connection sequence used to switch a Victron Smart
BatteryProtect over Bluetooth, in `src/victron/protect.*` and
`src/victron/protect_link.*`, are ported from **victron-lorable-remote** by
Roel Broersma, with BatteryProtect register evidence contributed there by
mraygalaxy.

- https://github.com/roelbroersma/victron-lorable-remote

victron-lorable-remote is distributed under the MIT License.
Copyright (c) 2026 Roel Broersma.

## Montserrat (SIL Open Font License 1.1)

`src/fonts/` holds two sizes of Montserrat Medium that LVGL does not ship
(52 px, and 96 px digits), generated with `tools/mkfont.py` from the
`Montserrat-Medium.ttf` bundled with LVGL. Montserrat is by Julieta
Ulanovsky and the Montserrat Project Authors, under the SIL Open Font
License 1.1.

- https://github.com/JulietaUla/Montserrat
