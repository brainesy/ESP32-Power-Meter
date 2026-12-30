#pragma once
#include <cstddef>
#include <cstdint>

// Victron Smart BatteryProtect: the messages VictronConnect itself uses to
// read and change a setting over a Bluetooth connection. Victron does not
// publish this; the framing here is a port of the transport in
// victron-lorable-remote by Roel Broersma (MIT; see NOTICE.md). This file is
// the part that needs no hardware.
//
// A message is a run of small CBOR records, sent in chunks of up to 20 bytes.
// The device grants "credits" that say how many chunks may be sent, and
// expects credits back for the chunks it sends.
namespace victron::protect {

// The setting that switches the load, and its two values.
constexpr uint16_t REG_PRODUCT = 0x0100;  // 4 bytes: 0, product id (low, high), variant
constexpr uint16_t REG_MODE = 0x0200;     // 1 byte
constexpr uint16_t REG_OUTPUT = 0xEDA8;   // 1 byte: 1 when the output is actually on
constexpr uint8_t MODE_ON = 3, MODE_OFF = 4;

// "Send me register `reg`": 6 bytes into out.
size_t getFrame(uint16_t reg, uint8_t out[8]);
// "Set the mode register to `mode`": 8 bytes into out.
size_t setModeFrame(uint8_t mode, uint8_t out[8]);

// Looks through one whole reply for the value of `reg` on device `instance`.
// False if it is not there, does not fit, or the reply is malformed.
bool findValue(const uint8_t* frame, size_t n, uint8_t instance, uint16_t reg, uint8_t* out, size_t capacity,
               size_t* length);

// Reads one whole reply for session news: which device instances exist
// (a bit each in `devices`), which subscription was acknowledged, and whether
// the request for `awaited` was refused. False if the reply is malformed.
bool sessionFrame(const uint8_t* frame, size_t n, uint32_t* devices, uint32_t* subscribed, uint8_t instance,
                  uint8_t subscribeTarget, uint16_t awaited, bool* rejected);

// Credit accounting for one connection.
struct Flow {
  uint16_t tx = 0, received = 0;
  uint8_t txLimit = 0;
  bool failed = true;

  // From the control characteristic's value, read once after connecting.
  bool init(const uint8_t* p, size_t n);
  // A notification on the control characteristic. False once the session is dead.
  bool control(const uint8_t* p, size_t n);
  bool takeTx();           // spend one credit to send a chunk
  void chunkReceived();    // a data chunk arrived
  uint8_t creditsToReturn();  // how many to hand back now (0 until 32 are owed)
};

}  // namespace victron::protect
