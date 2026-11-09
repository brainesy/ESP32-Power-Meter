# Solix S2000 BLE Gauge Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Firmware for the JCZN ESP32-2424S012 board that connects to an Anker Solix S2000 over BLE, shows battery %, time remaining, input/output watts and AC state on the round display, and toggles AC output behind a guarded gesture.

**Architecture:** Three layers with narrow interfaces. `solix/` is a pure C++17 protocol library (framing, TLV, crypto interface, negotiation/bind state machine, telemetry decode) with no ESP-IDF dependency, unit-tested on the host. `ble/` wraps NimBLE and runs the connection lifecycle state machine (also pure and host-tested) that drives `solix/`. `ui/` renders a snapshot with LVGL and emits one event (AC toggle confirmed). Everything hardware-bound is verified by the owner flashing and reading the serial log; everything else has host tests.

**Tech Stack:** PlatformIO `espressif32@6.12.0` (bundles ESP-IDF 5.5), C++17, NimBLE (IDF built-in, central only), mbedTLS (IDF built-in), LVGL 9, `esp_lcd` GC9A01 + `esp_lcd_touch_cst816s` components via IDF component manager, NVS. Host tests: PlatformIO `native` env with Unity.

**Spec:** `docs/superpowers/specs/2026-11-09-solix-s2000-ble-gauge-design.md`

## Global Constraints

- Board: ESP32-C3-MINI-1U, 4 MB flash, no PSRAM. Pins: LCD SCLK 6, MOSI 7, CS 10, DC 2, backlight 3; touch SDA 4, SCL 5, INT 0, RST 1, I2C addr 0x15; button GPIO 9.
- Framework: ESP-IDF via PlatformIO (`framework = espidf`). Arduino-ESP32 is forbidden. Bluedroid and Wi-Fi are compiled out; NimBLE central role only, max 1 connection.
- `src/solix/**` and the pure state machines (`ble/link_fsm`, `ui/ac_gesture`, `ui/format`, `board/button_logic`) must compile with no ESP-IDF headers so `pio test -e native` can build them.
- LVGL draw buffer: partial, 240×40 px, double-buffered. Only built-in LVGL fonts.
- Protocol source of truth: SolixBLE at commit `7a1780b287c20846371318773e130a0001e98053` (`SolixBLE/devices/as220.py`, `prime_device.py`, `device.py`, `const.py`). MIT licensed; add `NOTICE.md` crediting flip-dots/SolixBLE and moorecp.
- Timeouts (compile-time constants in `src/config.hpp`): bind window 60 s; bound-elsewhere detection 5 s after subscribe; telemetry loss 10 s; "off or out of range" after 120 s scanning; scan back-off 1 s doubling to 30 s; negotiation stage response timeout 15 s, overall 90 s; AC long-press 1000 ms; confirm overlay auto-cancel 8 s; AC confirmation wait 5 s, "No response" shown 3 s; backlight dim after 60 s to 20 %; factory reset hold 5 s.
- Exact UI copy: "BATTERY", "IN", "OUT", "⏻ AC ON", "⏻ AC OFF", "Press the power button on your S2000", "Didn't pair. Tap to retry.", "Paired to phone · tap to re-pair", "Searching…", "S2000 off or out of range", "Turn AC OFF?", "Turn AC ON?", "Yes", "Cancel", "Sending…", "No response", "AC command unverified on S2000", time formats "4h 10m to empty" / "1h 05m to full" / "—".
- `#define AC_COMMAND_VERIFIED 0` in `src/config.hpp`; the unverified line shows while it is 0.
- Commit after every task with a conventional-commit message.

## Review Focus

1. Telemetry frames that omit TLVs the C1000G2 has (the S2000 does this): every decoded field must report "absent", never read out of bounds. Test in Task 4.
2. Malformed notifications (wrong header, length mismatch, bad XOR checksum, truncated TLV): rejected without crashing or desynchronising. Tests in Tasks 2 and 3.
3. AES-GCM authentication failure on a session packet (happens when the phone has re-bound and our session key is stale): packet dropped, and after 3 consecutive failures the link renegotiates. Tests in Tasks 6 and 9.
4. Fragment stream interrupted (a new index-1 fragment arrives mid-sequence, or total changes): buffer restarts cleanly. Test in Task 5.
5. A touch that only wakes a dimmed backlight must not start the AC long-press. Test in Task 13.

---

## File Structure

```
platformio.ini                 envs: esp32c3 (espidf), native (host tests)
sdkconfig.defaults             NimBLE on, Bluedroid/WiFi off, log levels, partitions
partitions.csv                 single 3 MB app + nvs (no OTA)
NOTICE.md                      SolixBLE attribution
README.md                      flashing + milestone checklist for the owner
src/CMakeLists.txt             idf_component_register(SRC_DIRS ... REQUIRES ...)
src/idf_component.yml          lvgl/lvgl ^9, espressif/esp_lcd_gc9a01 ^2, espressif/esp_lcd_touch_cst816s ^1
src/config.hpp                 pins, timeouts, AC_COMMAND_VERIFIED
src/main.cpp                   app_main wiring
src/solix/bytes.hpp            Bytes = std::vector<uint8_t>; hex helpers
src/solix/packet.{hpp,cpp}     build/split/checksum
src/solix/tlv.{hpp,cpp}        TLV parse → TlvMap
src/solix/telemetry.{hpp,cpp}  Telemetry struct + decode(TlvMap)
src/solix/fragments.{hpp,cpp}  Reassembler
src/solix/crypto.hpp           ICrypto + protocol constants
src/solix/crypto_fake.hpp      FakeCrypto (host tests + selftest scaffolding)
src/solix/crypto_mbedtls.{hpp,cpp}  device impl (excluded from native)
src/solix/session.{hpp,cpp}    negotiation + bind state machine
src/solix/commands.{hpp,cpp}   subscribe / AC on / AC off payloads
src/ble/link_fsm.{hpp,cpp}     pure lifecycle state machine
src/ble/central.{hpp,cpp}      NimBLE glue (device only)
src/store/settings.{hpp,cpp}   NVS (device only)
src/board/board.{hpp,cpp}      SPI/I2C/backlight/button init (device only)
src/board/display.{hpp,cpp}    esp_lcd GC9A01 + LVGL port (device only)
src/board/touch.{hpp,cpp}      CST816 → LVGL indev (device only)
src/board/button_logic.hpp     pure: wake vs factory-reset hold
src/ui/model.hpp               Snapshot struct
src/ui/format.{hpp,cpp}        pure text/colour helpers
src/ui/ac_gesture.{hpp,cpp}    pure long-press/confirm state machine
src/ui/screen.{hpp,cpp}        LVGL layout (device only)
test/test_solix/*.cpp          Unity tests (native)
test/vectors.hpp               shared hex test vectors
```

`platformio.ini` native env uses `build_src_filter = +<solix/*> +<ble/link_fsm.cpp> +<ui/format.cpp> +<ui/ac_gesture.cpp> -<solix/crypto_mbedtls.cpp>` and `build_flags = -std=c++17 -DHOST_TEST`.

---

### Task 1: Project skeleton that builds for both targets

**Files:**
- Create: `platformio.ini`, `sdkconfig.defaults`, `partitions.csv`, `src/CMakeLists.txt`, `src/config.hpp`, `src/main.cpp`, `test/test_solix/test_smoke.cpp`, `NOTICE.md`, `.gitignore` (add `.pio/`)

- [ ] **Step 1: Write `test/test_solix/test_smoke.cpp`** with one Unity test `test_smoke_true` asserting `TEST_ASSERT_TRUE(true)`, plus `main()` calling `UNITY_BEGIN/RUN_TEST/UNITY_END`.

- [ ] **Step 2: Write `platformio.ini`** with `[env:esp32c3]` (`platform = espressif32@6.12.0`, `board = esp32-c3-devkitm-1`, `framework = espidf`, `monitor_speed = 115200`, `board_build.partitions = partitions.csv`, `build_flags = -std=gnu++17`) and `[env:native]` (`platform = native`, `test_framework = unity`, filters per File Structure).

- [ ] **Step 3: Write `sdkconfig.defaults`**: `CONFIG_BT_ENABLED=y`, `CONFIG_BT_NIMBLE_ENABLED=y`, `CONFIG_BT_BLUEDROID_ENABLED=n`, `CONFIG_BT_NIMBLE_ROLE_CENTRAL=y`, `CONFIG_BT_NIMBLE_ROLE_PERIPHERAL=n`, `CONFIG_BT_NIMBLE_ROLE_BROADCASTER=n`, `CONFIG_BT_NIMBLE_MAX_CONNECTIONS=1`, `CONFIG_BT_NIMBLE_ATT_PREFERRED_MTU=517`, `CONFIG_ESP_WIFI_ENABLED=n` (or `CONFIG_ESP32_WIFI_ENABLED=n` as the IDF version names it), `CONFIG_ESPTOOLPY_FLASHSIZE_4MB=y`, `CONFIG_PARTITION_TABLE_CUSTOM=y`, `CONFIG_LOG_DEFAULT_LEVEL_INFO=y`, `CONFIG_LOG_MAXIMUM_LEVEL_DEBUG=y`, `CONFIG_COMPILER_CXX_EXCEPTIONS=n`, `CONFIG_MBEDTLS_HARDWARE_AES=y`, `CONFIG_MBEDTLS_ECDH_C=y`, `CONFIG_MBEDTLS_ECP_DP_SECP256R1_ENABLED=y`, `CONFIG_MBEDTLS_GCM_C=y`.

- [ ] **Step 4: Write `partitions.csv`**: nvs 0x9000 24K, phy_init, factory app 3 MB.

- [ ] **Step 5: Write `src/main.cpp`** with `extern "C" void app_main()` that logs `"solix-gauge boot, build %s %s"` with `__DATE__`, `__TIME__`, and `src/config.hpp` with every constant from Global Constraints as `constexpr`.

- [ ] **Step 6: Run host tests**. Run: `pio test -e native`. Expected: `1 Tests 0 Failures`.

- [ ] **Step 7: Build firmware**. Run: `pio run -e esp32c3`. Expected: `SUCCESS`, and the "RAM/Flash" summary line shows the build fits. First run downloads ESP-IDF 5.5; allow 10+ minutes.

- [ ] **Step 8: Write `NOTICE.md`** crediting SolixBLE (MIT, flip-dots, moorecp PR #65, commit hash) and `README.md` stub with the flash command `pio run -e esp32c3 -t upload -t monitor`.

- [ ] **Step 9: Commit** `chore: project skeleton building for esp32c3 and native`.

---

### Task 2: Packet framing

**Files:**
- Create: `src/solix/bytes.hpp`, `src/solix/packet.hpp`, `src/solix/packet.cpp`, `test/vectors.hpp`, `test/test_solix/test_packet.cpp`

**Interfaces:**
- Produces: `using Bytes = std::vector<uint8_t>;` `Bytes fromHex(std::string_view)`; `std::string toHex(const Bytes&)`.
- Produces: `struct Packet { std::array<uint8_t,3> pattern; uint16_t cmd; Bytes payload; };` `Bytes buildPacket(const std::array<uint8_t,3>& pattern, uint16_t cmd, const Bytes& payload);` `std::optional<Packet> splitPacket(const Bytes& raw);` `uint8_t xorChecksum(const uint8_t* p, size_t n);`
- Constants: `PATTERN_NEGOTIATION = {0x03,0x00,0x01}`, `PATTERN_SESSION_TX = {0x03,0x00,0x0f}`, `PATTERN_SESSION_RX_A = {0x03,0x01,0x0f}`, `PATTERN_SESSION_RX_B = {0x03,0x01,0x11}`.

Packet layout: `ff 09 | len LE16 (whole packet incl. checksum) | pattern 3 | cmd BE16 | payload | xor of all preceding bytes`.

- [ ] **Step 1: Write `test/vectors.hpp`** holding these hex strings as `constexpr const char*`:
  - `V1_INFO_PLAINTEXT = "00a10103a2054553503332a307302e302e302e33a4114150434450544330473237343030343639a506007f1d6d77a0"`
  - `V1_INFO_CIPHERTEXT = "ab273ed1443f6ce1ae873a6a4c5f48e5ad49ade39ef581d2b5abb0027761bc0ce7aefc774aa08a9abf6c6914c6aa6b9eed987037bcc45ca0ca746ccd4b3b4d"`
  - `V2_PACKET_4829 = "ff0949000300014829" + V1_INFO_CIPHERTEXT + "8d"`
  - `V3_TS = "b61f8e6a"`, `V3_STAGE01_PLAIN = "a104b61f8e6a"`, `V3_STAGE01_CIPHER = "0a8289cd685082a8e602296e778a389824d851a352c4"`
  - `V4_OUR_PRIV = "754744d72984c378bc4fa77d7fcdf6bbb6d9df119fa9be4948eb8a3b4cd6071f"`, `V4_OUR_PUB = "d5e3020a220079c96517fd47d6023df4f5530914cc6843aaad76cf888537c4cd7db4c879056ea7d5ff83696f0f32bd7034b251396bf0b1bb1f37a7446857d1a6"`, `V4_DEV_PUB = "0217e617f0b6443928278f96999e69a23a4f2c152bdf6d6cdf66e5b80282d4ed194a7debcb97712d2dda3ca85aa8765a56f45fc758599652f2897c65306e5794"`, `V4_SHARED = "0f67264f714c422c5599af57fcff3928697e1a4d0b5bc7af450e4b0c92639c79"`
  - `V5_SUBSCRIBE_PLAIN = "a10121a2020401fe04b61f8e6a"`, `V5_SUBSCRIBE_PACKET = "ff09270003000f410024e085318d2a73e6a9e086fd4e075a18cf8d053276804b3606b2f9242c5c"` (encrypted with V4_SHARED)
  - `V6_BIND_PLAIN = "a104b61f8e6aa22461353232303030302d353031312d343030302d623030302d303030303030303030303031a3114150434450544330473237343030343639a40100"` (uuid `a5220000-5011-4000-b000-000000000001`, serial `APCDPTC0G27400469`)
  - `V7_AC_OFF_PLAIN = "a10121a2020100fe04b61f8e6a"`
  - `V8_TELEMETRY_PLAIN` = the 287-byte decrypted `c421` payload from SolixBLE `tests/test_as220.py::REAL_TELEMETRY` (copy verbatim, it begins `00a10131a221062011415043...` and ends `...fe0503b61f8e6a`).

- [ ] **Step 2: Write failing tests** in `test_packet.cpp`: `test_build_matches_vector` (build `PATTERN_NEGOTIATION`, `0x4829`, V1 ciphertext → equals V2), `test_split_roundtrip` (split V2 → pattern/cmd/payload match), `test_split_rejects_bad_header`, `test_split_rejects_length_mismatch`, `test_split_rejects_bad_checksum`, `test_split_rejects_too_short` (fewer than 10 bytes).

- [ ] **Step 3: Run** `pio test -e native -f test_packet`. Expected: compile failure (missing header).

- [ ] **Step 4: Implement** `bytes.hpp`, `packet.hpp/.cpp` per Interfaces.

- [ ] **Step 5: Run** `pio test -e native -f test_packet`. Expected: all pass.

- [ ] **Step 6: Commit** `feat(solix): packet framing with xor checksum`.

---

### Task 3: TLV parsing

**Files:**
- Create: `src/solix/tlv.hpp`, `src/solix/tlv.cpp`, `test/test_solix/test_tlv.cpp`

**Interfaces:**
- Produces: `using TlvMap = std::map<uint8_t, Bytes>;` `TlvMap parseTlv(const uint8_t* p, size_t n);` Semantics (from `device.py::_parse_payload`): skip one leading `0x00` if present; loop `id(1) len(1) data(len)`; an id with no bytes left maps to empty; a truncated final entry stops parsing and returns what was parsed so far (never throws).
- Produces helpers: `std::optional<uint32_t> tlvUintLE(const TlvMap&, uint8_t id, size_t begin, size_t end);` (little-endian, `end` exclusive, `end=0` means to the end; absent id or out-of-range slice → nullopt) and `std::optional<int32_t> tlvIntLE(...)` (sign-extend from the slice width), `std::optional<std::string> tlvAscii(...)`.

- [ ] **Step 1: Write failing tests**: `test_parse_real_telemetry_keys` (parse V8 → contains ids a1,a2,a5,a6,a7,a8,aa,d9,f0,fe; `a5` is 6 bytes `041a00646400`), `test_leading_zero_stripped`, `test_truncated_entry_returns_partial` (`a1 01 05 a2 05 01` → only a1), `test_uint_le_slice` (a6 slice [7,9) of `043d000000000013016401000000` → 275), `test_absent_id_is_nullopt`, `test_out_of_range_slice_is_nullopt`.

- [ ] **Step 2: Run** `pio test -e native -f test_tlv`. Expected: compile failure.

- [ ] **Step 3: Implement** `tlv.hpp/.cpp`.

- [ ] **Step 4: Run** tests. Expected: pass.

- [ ] **Step 5: Commit** `feat(solix): tlv parser`.

---

### Task 4: Telemetry decode

**Files:**
- Create: `src/solix/telemetry.hpp`, `src/solix/telemetry.cpp`, `test/test_solix/test_telemetry.cpp`

**Interfaces:**
- Produces:
  ```cpp
  enum class ChargingStatus : uint8_t { Idle=0, Discharging=1, Charging=2, Unknown=255 };
  struct Telemetry {
    std::optional<uint8_t> soc, health;           // a5[3], a5[4]
    std::optional<int8_t>  temperatureC;          // a5[1] signed
    ChargingStatus charging = ChargingStatus::Unknown; // a5[2]
    std::optional<uint16_t> powerOutW;            // a6[1:3]
    std::optional<uint16_t> acInW;                // a6[3:5]
    std::optional<uint16_t> timeRemainingTenths;  // a6[7:9]
    std::optional<bool> acOutputOn;               // a7[1]==1
    std::optional<uint16_t> acOutW;               // a7[2:4]
    std::optional<uint16_t> solarInW;             // a8[2:]
    std::optional<bool> usbOutputOn;              // aa[1]==1
    std::optional<uint16_t> usbW;                 // aa[2:]
    std::optional<bool> acInputConnected;         // f0[1]==1
    std::optional<uint8_t> socMax, socMin;        // d9[4], d9[5]
    std::string serial, model;                    // a2[3:20], a2[22:27]
    std::optional<uint16_t> inputW() const;       // acInW + solarInW (nullopt if both absent)
    std::optional<uint16_t> outputW() const;      // powerOutW, else acOutW + usbW
  };
  Telemetry decodeTelemetry(const TlvMap&);
  ```

- [ ] **Step 1: Write failing tests** from `test_as220.py`: `test_real_frame` (V8 → serial `APCDPTC0G27400469`, model `AS220`, soc 100, health 100, Idle, temp 26, powerOut 55, acIn 55, acOutputOn true, acOut 55, solar 0, usb off, usbW 0, timeRemaining 0, acInputConnected true, socMax 100, socMin 1), `test_time_remaining_tenths` (map with only a6 = `043d000000000013016401000000` → 275), `test_missing_tlvs_are_nullopt` (map with only a1 → every optional nullopt, serial empty, `inputW()` nullopt, charging Unknown), `test_output_fallback` (a7+aa present, a6 absent → outputW = acOut + usb).

- [ ] **Step 2: Run** tests → compile failure. **Step 3: Implement.** **Step 4: Run** → pass.

- [ ] **Step 5: Commit** `feat(solix): telemetry decode for AS220`.

---

### Task 5: Fragment reassembly

**Files:**
- Create: `src/solix/fragments.hpp`, `src/solix/fragments.cpp`, `test/test_solix/test_fragments.cpp`

**Interfaces:**
- Produces: `class Reassembler { public: std::optional<Bytes> push(uint16_t cmd, const Bytes& payload); void reset(); };` First payload byte: high nibble = 1-based index, low nibble = total. `total <= 1` → return `payload[1:]` immediately. Otherwise buffer per `cmd`; a fragment with index 1 restarts that cmd's buffer; return the concatenation in index order once `total` distinct indices are held.

- [ ] **Step 1: Write failing tests**: `test_single_passthrough`, `test_two_fragments_in_order`, `test_two_fragments_out_of_order`, `test_restart_on_index_one` (push 1/2, push 1/2 again with different bytes, push 2/2 → result uses the second index-1 data), `test_separate_cmds_do_not_mix` (c900 and c421 interleaved), `test_empty_payload_is_nullopt`.

- [ ] **Step 2–4:** run (fail) → implement → run (pass).

- [ ] **Step 5: Commit** `feat(solix): fragment reassembler`.

---

### Task 6: Crypto interface, fake, and mbedTLS implementation

**Files:**
- Create: `src/solix/crypto.hpp`, `src/solix/crypto_fake.hpp`, `src/solix/crypto_mbedtls.hpp`, `src/solix/crypto_mbedtls.cpp`, `test/test_solix/test_crypto_fake.cpp`
- Modify: `src/main.cpp` (call selftest at boot)

**Interfaces:**
- Produces in `crypto.hpp`:
  ```cpp
  constexpr uint8_t NEGOTIATION_KEY[16]  = /* b8ff7422955d4eb6d554a2c470280559 */;
  constexpr uint8_t NEGOTIATION_NONCE[12]= /* 6ba3e3f2f3a60f2971ce5d1f */;
  constexpr uint8_t AAD[16]              = /* 3322110077665544bbaa9988ffeeddcc */;
  struct ICrypto {
    virtual bool gcmSeal(const uint8_t key[16], const uint8_t nonce[12], const Bytes& pt, Bytes& out) = 0; // out = ct || tag16
    virtual bool gcmOpen(const uint8_t key[16], const uint8_t nonce[12], const Bytes& ctAndTag, Bytes& out) = 0; // false on tag mismatch
    virtual bool ecdhGenerate(std::array<uint8_t,64>& pubXY) = 0;        // fresh P-256 keypair, keeps private
    virtual bool ecdhShared(const std::array<uint8_t,64>& peerXY, std::array<uint8_t,32>& secret) = 0; // x-coordinate
    virtual void randomBytes(uint8_t* p, size_t n) = 0;
  };
  ```
- `FakeCrypto : ICrypto`: seal = pt ++ 16×`0xEE`; open = strip tag if it is 16×`0xEE` else false; `ecdhGenerate` fills pub with `0x11…`; `ecdhShared` returns `0x22…`; random = counter.
- `MbedtlsCrypto : ICrypto` plus `bool setPrivateForTest(const uint8_t d[32]);` and `bool cryptoSelftest(MbedtlsCrypto&)` which checks V1 (seal of V1 plaintext == V1 ciphertext and open round-trips), V3, and V4 (set private, compute shared with V4_DEV_PUB == V4_SHARED, and public == V4_OUR_PUB). Logs `crypto selftest: PASS` or each failing vector name.

- [ ] **Step 1: Write failing tests** for FakeCrypto: `test_fake_roundtrip`, `test_fake_rejects_bad_tag`.
- [ ] **Step 2–4:** run → implement `crypto.hpp`, `crypto_fake.hpp` → pass.
- [ ] **Step 5: Implement `crypto_mbedtls.cpp`** with `mbedtls_gcm_*` (`mbedtls_gcm_crypt_and_tag` / `mbedtls_gcm_auth_decrypt`, tag 16), `mbedtls_ecdh_context` on `MBEDTLS_ECP_DP_SECP256R1` with `mbedtls_ecdh_gen_public` seeded from `esp_fill_random`, shared via `mbedtls_ecdh_compute_shared` written big-endian into 32 bytes. Guard the file with `#ifndef HOST_TEST`.
- [ ] **Step 6: Call `cryptoSelftest` from `app_main`** and build: `pio run -e esp32c3`. Expected: SUCCESS.
- [ ] **Step 7: Commit** `feat(solix): crypto interface, fake, mbedTLS impl with boot selftest`.

**Owner milestone M1:** flash and send the boot log. Expected line: `crypto selftest: PASS`.

---

### Task 7: Negotiation and bind session state machine

**Files:**
- Create: `src/solix/session.hpp`, `src/solix/session.cpp`, `test/test_solix/test_session.cpp`

**Interfaces:**
- Produces:
  ```cpp
  struct SessionConfig { std::string clientUuid; /*36 chars*/ bool bindMode; std::string timezone = "GMT0"; };
  class Session {
  public:
    Session(ICrypto&, SessionConfig, uint32_t sessionUnixTime);
    Bytes start();                                   // packet for stage 0x4001
    std::vector<Bytes> onNegotiationPacket(uint16_t cmd, const Bytes& payload); // 0..1 packets to write
    bool authed() const; const std::string& deviceSerial() const;
    bool hasSharedSecret() const;
    Bytes sealSession(const Bytes& plaintext) const; // GCM with secret[0:16]/[16:28]
    bool openSession(const Bytes& ctTag, Bytes& out) const;
    Bytes buildSessionPacket(uint16_t cmd, const Bytes& plaintext) const; // PATTERN_SESSION_TX
  };
  ```
- Stage table (ts = sessionUnixTime LE32; `nego()` = GCM with static key/nonce; `sess()` = shared-secret GCM). Replies use `PATTERN_NEGOTIATION`:
  - `start()` → cmd `0x4001`, nego(`a1 04 ts`)
  - on `0x4801` → `0x4003`, nego(`a1 04 ts a3 01 20 a4 02 00 f0`)
  - on `0x4803` → `0x4029`, nego(`a1 04 ts`)
  - on `0x4829` → nego-open payload, skip status byte, `deviceSerial = tlv a4`; reply `0x4005`, nego(`a1 04 ts a3 01 20 a4 02 fd 00 a5 01 44 a6 01 02`)
  - on `0x4805` → `ecdhGenerate`; reply `0x4021`, nego(`a1 40 <pub64>`)
  - on `0x4821` → nego-open, skip status byte, peer = tlv a1 (64 B), `ecdhShared`; reply `0x4022`, sess(`a1 04 ts` [+ `a2 24 <uuid36>` if bindMode] + `a3 04 40 38 00 00` + `a5 <len> <timezone>`)
  - on `0x4822` → `0x4027`, sess(`a1 04 ts a2 24 <uuid36>`)
  - on `0x4827` → `0x4023`: if bindMode and serial known: sess(`a1 04 ts a2 24 <uuid> a3 <len> <serial> a4 01 00`) else sess(`a1 01 21 a2 02 04 01 fe 04 ts`)
  - on `0x4823` → authed = true; sess-open payload, if tlv a1 length ≥ 10 → deviceSerial
  - after authed, `0x4822`/`0x4827` → no reply (would re-arm bind confirmation). Unknown cmd → no reply.

- [ ] **Step 1: Write failing tests** with FakeCrypto (so plaintexts are inspectable as `packet.payload` minus 16-byte tag): `test_start_is_4001_with_ts` (ts `0x6a8e1fb6` → plaintext == V3_STAGE01_PLAIN), `test_4829_captures_serial_and_replies_4005` (payload = V1 plaintext ++ fake tag → serial `APCDPTC0G27400469`), `test_4805_sends_64_byte_pubkey`, `test_4821_derives_secret_and_sends_4022_with_uuid_in_bind_mode`, `test_4821_omits_uuid_when_not_binding`, `test_4827_bind_payload` (equals V6 with uuid `a5220000-5011-4000-b000-000000000001`, ts as V3), `test_4827_normal_payload`, `test_4823_sets_authed`, `test_repeat_4827_after_auth_ignored`, `test_unknown_cmd_no_reply`, `test_bad_tag_on_4821_no_reply_and_no_secret`.

- [ ] **Step 2–4:** run → implement → pass.
- [ ] **Step 5: Commit** `feat(solix): negotiation and bind session state machine`.

---

### Task 8: Command builders

**Files:**
- Create: `src/solix/commands.hpp`, `src/solix/commands.cpp`, `test/test_solix/test_commands.cpp`

**Interfaces:**
- Produces: `Bytes subscribePayload(uint32_t nowUnix);` → `a1 01 21 a2 02 04 01 fe 04 <now LE32>`; `Bytes acOutputPayload(bool on, uint32_t nowUnix);` → `a1 01 21 a2 02 01 <01|00> fe 04 <now>`; `constexpr uint16_t CMD_SUBSCRIBE = 0x4100, CMD_AC_OUTPUT = 0x4101;` `constexpr uint16_t TELEMETRY_CMDS[] = {0xc900, 0xc421};` Mark `CMD_AC_OUTPUT` and `acOutputPayload` with a comment: inherited from C1000G2, unverified on S2000.

- [ ] **Step 1: Tests:** `test_subscribe_matches_v5_plain`, `test_ac_off_matches_v7_plain`, `test_ac_on_last_payload_byte_is_01`.
- [ ] **Step 2–4:** run → implement → pass. **Step 5: Commit** `feat(solix): subscribe and AC command payloads`.

---

### Task 9: Link lifecycle state machine (pure)

**Files:**
- Create: `src/ble/link_fsm.hpp`, `src/ble/link_fsm.cpp`, `test/test_solix/test_link_fsm.cpp`

**Interfaces:**
- Produces:
  ```cpp
  enum class LinkState { Boot, Scanning, Connecting, Negotiating, BindPrompt, BindFailed, Subscribing, Live, BoundElsewhere, Lost, Off };
  enum class AcCmdState { Idle, Sending, NoResponse };
  struct LinkInputs { bool haveSavedBind; };
  struct Event { enum Kind { Tick, ScanFound, Connected, Disconnected, Packet, UserTapRepair, UserAcToggle } kind; Bytes data; bool flag; uint32_t nowMs; };
  struct Action { enum Kind { StartScan, StopScan, Connect, Disconnect, Write, SaveBound, ClearBound, Log } kind; Bytes data; std::string text; };
  class LinkFsm {
  public:
    LinkFsm(ICrypto&, std::string clientUuid, LinkInputs, uint32_t (*unixNow)());
    std::vector<Action> handle(const Event&);
    LinkState state() const; AcCmdState acState() const;
    const std::optional<Telemetry>& telemetry() const; uint32_t lastTelemetryMs() const;
  };
  ```
- Rules (ms timings from `config.hpp`):
  - Boot→Scanning on first Tick (StartScan). ScanFound→Connecting (Connect). Connected→Negotiating: new `Session` (bindMode = !haveSavedBind), Write(start()).
  - Negotiating: Packet with `PATTERN_NEGOTIATION` → Session replies → Writes. No negotiation packet for 15 s → Write(start()) again; 90 s total → Disconnect, back to Scanning. On `authed()`: if bindMode → BindPrompt; else Subscribing. Both send subscribe (`buildSessionPacket(CMD_SUBSCRIBE, subscribePayload(now))`).
  - BindPrompt: resend subscribe every 1 s; first telemetry → SaveBound, Live; 60 s → BindFailed. BindFailed + UserTapRepair → Disconnect then Scanning with bindMode forced true on next connect.
  - Subscribing: telemetry within 5 s → Live; else → BoundElsewhere (stay connected, no further writes). BoundElsewhere + UserTapRepair → Disconnect, reconnect in bind mode.
  - Session packets (`PATTERN_SESSION_RX_A/B`, cmd in TELEMETRY_CMDS): Reassembler → `openSession` → `parseTlv` → `decodeTelemetry`; update `lastTelemetryMs`. `openSession` false → count; 3 consecutive → Disconnect → Scanning.
  - Live: no telemetry for 10 s or Disconnected → Lost (StartScan). Scanning with no ScanFound: back-off 1,2,4,…,30 s between StartScan actions; 120 s cumulative → Off (keep scanning every 30 s). ScanFound from Lost/Off → Connecting.
  - UserAcToggle in Live: Write(`buildSessionPacket(CMD_AC_OUTPUT, acOutputPayload(!acOutputOn, now))`), AcCmdState::Sending, remember target; telemetry with `acOutputOn == target` → Idle; 5 s without → NoResponse; 3 s later → Idle. UserAcToggle outside Live → ignored.
  - Every state change emits `Action::Log` with the state name.

- [ ] **Step 1: Write failing tests** (FakeCrypto; helper `feedNegotiation(fsm)` that pushes 4801,4803,4829,4805,4821,4822,4827,4823 with fake-tagged payloads; helper `telemetryPacket(acOn)` that builds a `c421` single-fragment packet whose plaintext is V8 with `a7[1]` set accordingly): `test_first_run_goes_to_bind_prompt`, `test_bind_confirmed_by_telemetry_saves_bound`, `test_bind_timeout_60s`, `test_saved_bind_subscribes_then_live`, `test_no_telemetry_5s_after_subscribe_is_bound_elsewhere`, `test_repair_tap_from_bound_elsewhere_reconnects_in_bind_mode`, `test_live_loss_after_10s`, `test_scan_backoff_doubles_to_30s`, `test_off_after_120s_scanning`, `test_negotiation_restart_after_15s_and_abort_at_90s`, `test_three_bad_tags_disconnect`, `test_ac_toggle_sends_4101_and_confirms_from_telemetry`, `test_ac_toggle_no_response_after_5s_then_idle_3s_later`, `test_ac_toggle_ignored_when_not_live`.

- [ ] **Step 2–4:** run → implement → pass. **Step 5: Commit** `feat(ble): link lifecycle state machine`.

---

### Task 10: NVS settings

**Files:**
- Create: `src/store/settings.hpp`, `src/store/settings.cpp`

**Interfaces:**
- Produces: `struct Settings { bool hasAddr; uint8_t addr[6]; uint8_t addrType; char clientUuid[37]; bool bound; };` `Settings loadSettings();` (generates and persists a random v4 UUID string via `esp_fill_random` if none stored), `void saveSettings(const Settings&);` `void clearSettings();` NVS namespace `"solix"`, keys `addr`, `atype`, `uuid`, `bound`.

- [ ] **Step 1: Implement** with `nvs_flash_init` (erase and retry on `ESP_ERR_NVS_NO_FREE_PAGES`/`NEW_VERSION_FOUND`).
- [ ] **Step 2: In `app_main`,** load settings and log `client uuid %s, bound=%d, addr=%s`. Build: `pio run -e esp32c3` → SUCCESS.
- [ ] **Step 3: Commit** `feat(store): nvs settings with generated client uuid`.

---

### Task 11: NimBLE central glue

**Files:**
- Create: `src/ble/central.hpp`, `src/ble/central.cpp`
- Modify: `src/main.cpp`

**Interfaces:**
- Produces: `class Central { public: void init(Callbacks); void startScan(); void stopScan(); void connect(const uint8_t addr[6], uint8_t type); void disconnect(); bool write(const Bytes&); };` with `struct Callbacks { std::function<void(const uint8_t addr[6], uint8_t type, std::string name)> onFound; std::function<void()> onConnected; std::function<void()> onDisconnected; std::function<void(const Bytes&)> onNotify; };`
- Behaviour: scan filter = advertisement contains 16-bit service UUID `0xFF09`; on connect request MTU 517, discover characteristics by UUID across all services: write `8c850002-0302-41c5-b46e-cf057c562025`, notify `8c850003-0302-41c5-b46e-cf057c562025`; enable notifications via CCCD; `write` uses write-without-response if the characteristic has that property, else write with response. Log every TX/RX packet as hex at DEBUG, and at INFO: found, connected, mtu, discovered, disconnected (with reason).
- `main.cpp`: a FreeRTOS task `link_task` owning a `LinkFsm` and `Central`; a queue of `Event`s fed from NimBLE callbacks and a 250 ms tick timer; `Action`s executed by calling `Central`. `unixNow()` = build-time epoch (parse `__DATE__`/`__TIME__`) + `esp_timer_get_time()/1e6`. `SaveBound`/`ClearBound` update NVS. Log decoded telemetry at INFO every change: `soc=%d%% chg=%d in=%dW out=%dW ac=%d tleft=%d`.

- [ ] **Step 1: Implement** `central.cpp` with `nimble_port_init`, `ble_hs_cfg.sync_cb` → scan, `ble_gap_disc` with `BLE_HS_FOREVER`, `ble_gap_connect`, `ble_gattc_exchange_mtu`, `ble_gattc_disc_all_chrs` per service, `ble_gattc_write_flat` to the CCCD (`0x2902`) value `01 00`.
- [ ] **Step 2: Wire `main.cpp`** per Interfaces. Build: `pio run -e esp32c3` → SUCCESS; note RAM/flash figures in the commit body.
- [ ] **Step 3: Commit** `feat(ble): nimble central and link task`.

**Owner milestone M2:** flash with the Anker app closed. Expected log sequence: `found S2000`, `connected mtu=…`, `state Negotiating`, `state BindPrompt` (first run) → press the S2000 power button → `state Live` and `soc=…` lines once per second. Send the full log back. If `BoundElsewhere` appears instead, the app still holds the binding: force-quit it and tap re-pair (until Task 15, re-pair is triggered by pressing GPIO 9 once).

---

### Task 12: Display and touch bring-up with LVGL

**Files:**
- Create: `src/idf_component.yml`, `src/board/board.hpp`, `src/board/board.cpp`, `src/board/display.hpp`, `src/board/display.cpp`, `src/board/touch.hpp`, `src/board/touch.cpp`
- Modify: `src/CMakeLists.txt`, `src/main.cpp`

**Interfaces:**
- Produces: `void boardInit();` (SPI2 bus on 6/7, I2C0 on 4/5 at 400 kHz, LEDC PWM on GPIO 3, GPIO 9 input pull-up), `void setBacklight(uint8_t percent);` `void displayInit();` (esp_lcd GC9A01 panel: 240×240, 16-bit, SPI 40 MHz, DC 2, CS 10, RST −1, LVGL display with two 240×40 buffers in internal RAM, flush via `esp_lcd_panel_draw_bitmap`, `lv_tick` from `esp_timer` 1 ms periodic), `void touchInit();` (esp_lcd_touch_cst816s at 0x15, INT 0, RST 1, registered as LVGL pointer indev), `void uiTask(void*)` calling `lv_timer_handler` every 5 ms under a `lvglLock()/lvglUnlock()` mutex.

- [ ] **Step 1: Write `src/idf_component.yml`**: `lvgl/lvgl: "^9.2"`, `espressif/esp_lcd_gc9a01: "^2.0"`, `espressif/esp_lcd_touch_cst816s: "^1.0"`. If PlatformIO fails to resolve the component manager, fall back to cloning those three repos as git submodules under `components/` and leave a note in README.
- [ ] **Step 2: Implement** per Interfaces, with a temporary label "solix-gauge" centred and a touch callback logging `touch x=%d y=%d`. Dark background `0x0b0f14`.
- [ ] **Step 3: Build:** `pio run -e esp32c3` → SUCCESS. Check the RAM figure; LVGL buffers must be ≈38 KB.
- [ ] **Step 4: Commit** `feat(board): gc9a01 display, cst816 touch, lvgl port`.

**Owner milestone M3:** flash. Expected: dark screen with "solix-gauge" text; touching logs coordinates; backlight on. Report whether the image is rotated or mirrored (fix with `esp_lcd_panel_swap_xy/mirror` in a follow-up commit) and whether the display needed a reset line.

---

### Task 13: Pure UI helpers: formatting and AC gesture

**Files:**
- Create: `src/ui/model.hpp`, `src/ui/format.hpp`, `src/ui/format.cpp`, `src/ui/ac_gesture.hpp`, `src/ui/ac_gesture.cpp`, `test/test_solix/test_format.cpp`, `test/test_solix/test_ac_gesture.cpp`

**Interfaces:**
- `model.hpp`: `struct Snapshot { LinkState link; AcCmdState acCmd; std::optional<Telemetry> t; bool backlightDimmed; };`
- `format.hpp`: `std::string formatTimeRemaining(std::optional<uint16_t> tenths, ChargingStatus);` (`250`,Discharging → `"25h 00m to empty"`; `41`,Discharging → `"4h 06m to empty"`; `10`,Charging → `"1h 00m to full"`; Idle or nullopt → `"—"`), `std::string formatWatts(std::optional<uint16_t>)` (`318` → `"318 W"`, nullopt → `"— W"`), `enum class RingColor { Green, Amber, Red, Grey }; RingColor ringColor(std::optional<uint8_t> soc, bool connected);` (≥20 Green, 10–19 Amber, <10 Red, disconnected or nullopt Grey), `std::string statusLine(LinkState)` (Scanning/Lost → "Searching…", BoundElsewhere → "Paired to phone · tap to re-pair", Off → "S2000 off or out of range", BindFailed → "Didn't pair. Tap to retry.", else "").
- `ac_gesture.hpp`:
  ```cpp
  enum class AcUi { Idle, Holding, Confirm, Sending };
  class AcGesture {
  public:
    void press(uint32_t nowMs, bool screenWasDimmed); // dimmed press is ignored entirely
    void release(uint32_t nowMs);
    void tick(uint32_t nowMs);
    void confirmYes(); void confirmCancel();
    void commandFinished();              // link reports Idle again
    AcUi state() const; uint8_t holdPercent() const; // 0..100 while Holding
    bool consumeToggleRequest();         // true once after confirmYes
  };
  ```
  Holding → Confirm at 1000 ms; release before → Idle; Confirm auto-cancels 8000 ms after it appeared.

- [ ] **Step 1: Tests:** `test_format_time_cases` (the four cases above), `test_format_watts`, `test_ring_color_thresholds`, `test_status_lines`; `test_hold_1s_shows_confirm`, `test_release_early_cancels`, `test_hold_percent_at_500ms_is_50`, `test_confirm_autocancel_8s`, `test_yes_emits_toggle_once`, `test_press_while_dimmed_ignored`.
- [ ] **Step 2–4:** run → implement → pass. **Step 5: Commit** `feat(ui): formatting helpers and AC gesture state machine`.

---

### Task 14: LVGL screen

**Files:**
- Create: `src/ui/screen.hpp`, `src/ui/screen.cpp`
- Modify: `src/main.cpp`

**Interfaces:**
- Produces: `void screenCreate(AcGesture&);` `void screenRender(const Snapshot&, const AcGesture&);` (called from the UI task every 100 ms; sets each label's text only when it differs from the cached string; arc value only when soc changes).
- Layout on 240×240 (mockup `.superpowers/brainstorm/*/content/layout-v2.html`, option A): `lv_arc` radius 108, width 12, start at 270°, range 0–100, colour per `ringColor` (Green `0x4cd37a`, Amber `0xffb547`, Red `0xff5c5c`, Grey `0x394552`); Bluetooth dot 8 px at y=22 (grey `0x394552` scanning, blue `0x3fa9f5` connected/live, amber `0xffb547` BoundElsewhere, blinking blue 500 ms in BindPrompt); "BATTERY" label `lv_font_montserrat_12` at y=38; soc `lv_font_montserrat_48` at y=56 with "%" `montserrat_20`; time/status line `montserrat_12` at y=112 (shows `statusLine` when non-empty, else `formatTimeRemaining`); IN/OUT columns at y=140 with labels `montserrat_12` and values `montserrat_20` in Green/Amber; AC pill `lv_btn` 110×28 at y=196, text "⏻ AC ON"/"⏻ AC OFF" (use `LV_SYMBOL_POWER` for ⏻), green bg when on, `0x1d2733` when off; pill shows a fill proportional to `holdPercent()` while Holding and "Sending…"/"No response" text per `AcCmdState`.
- Overlays: BindPrompt full-screen "Press the power button on your S2000" with blinking dot; Confirm overlay "Turn AC OFF?"/"Turn AC ON?" with two 90×44 buttons "Yes"/"Cancel", plus `montserrat_12` line "AC command unverified on S2000" when `AC_COMMAND_VERIFIED == 0`.
- Touch routing: pill `LV_EVENT_PRESSED` → `AcGesture::press`, `LV_EVENT_RELEASED/PRESS_LOST` → `release`; tap on the status line in BoundElsewhere/BindFailed → `Event::UserTapRepair`; `consumeToggleRequest()` → `Event::UserAcToggle`.
- When disconnected (not Live), value labels use opacity 40 %.

- [ ] **Step 1: Implement** and wire into `main.cpp` (UI task builds the Snapshot from the link task's mutex-guarded copy).
- [ ] **Step 2: Build:** `pio run -e esp32c3` → SUCCESS.
- [ ] **Step 3: Commit** `feat(ui): gauge screen, bind prompt and AC confirm overlay`.

---

### Task 15: Backlight dimming and side button

**Files:**
- Create: `src/board/button_logic.hpp`, `test/test_solix/test_button_logic.cpp`
- Modify: `src/main.cpp`, `src/board/board.cpp`

**Interfaces:**
- `button_logic.hpp` (pure): `class ButtonLogic { public: enum class Out { None, Wake, FactoryReset }; Out update(bool pressed, uint32_t nowMs); };` → `Wake` on press edge; `FactoryReset` once when held ≥ 5000 ms.
- Backlight: `class BacklightPolicy { public: void activity(uint32_t nowMs); uint8_t percent(uint32_t nowMs) const; bool dimmed(uint32_t nowMs) const; };` 100 % until 60 s after last activity, then 20 %.
- `main.cpp`: any LVGL press and button `Wake` → `activity()`; `dimmed()` feeds `AcGesture::press(..., screenWasDimmed)`; `FactoryReset` → `clearSettings()` then `esp_restart()`. In Task 11's interim, GPIO 9 short press also raised `UserTapRepair`; remove that now that the screen handles it.

- [ ] **Step 1: Tests:** `test_wake_on_press_edge_only`, `test_factory_reset_once_at_5s`, `test_backlight_dims_after_60s`, `test_activity_restores_full`.
- [ ] **Step 2–4:** run → implement → pass. Build firmware → SUCCESS.
- [ ] **Step 5: Commit** `feat: backlight dimming and side-button wake/factory reset`.

---

### Task 16: README, milestone checklist, final verification

**Files:**
- Modify: `README.md`

- [ ] **Step 1: Write README**: what it is, hardware, flash command, first-run pairing steps, what each on-screen state means, the AC "unverified" caveat and how to flip `AC_COMMAND_VERIFIED`, factory reset, and the milestone log checklist (M1–M4) with the expected log lines from Tasks 6, 11, 12 and a final M4: live gauge updates, AC long-press → confirm → telemetry flips `ac=`.
- [ ] **Step 2: Run everything:** `pio test -e native` → all pass; `pio run -e esp32c3` → SUCCESS. Record the final RAM/Flash line in README.
- [ ] **Step 3: Commit** `docs: readme and owner milestone checklist`.

**Owner milestone M4:** flash, confirm the gauge shows live numbers, then with nothing important plugged in try the AC long-press and report whether `ac=` flips in the log and on the S2000.

---

## Self-review notes

- Spec coverage: goals 1–5, lifecycle steps 1–7, AC control, backlight/button, logging, architecture, owner decisions all map to Tasks 4, 9, 11–15. Non-goals untouched.
- Review Focus items 1–5 are pinned to tests in Tasks 4, 2/3, 6/9, 5, 13.
- Known gap carried as a logged risk, not a task: the S2000 may reject the build-time-based unix timestamp. If M2 stalls after `0x4022` with no `0x4822`, the first thing to try is seeding `unixNow()` from the owner's current time via a serial command.
