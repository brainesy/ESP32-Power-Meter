#include "victron/protect.hpp"

#include <cstring>

// Ported from victron-lorable-remote (esp8684/main/victron_frames.h and
// victron_transport.h) by Roel Broersma, MIT licence.
namespace victron::protect {

namespace {
struct Cursor {
  const uint8_t* p;
  size_t n, at;
};

bool head(Cursor& c, unsigned& major, uint32_t& v) {
  if (c.at >= c.n) return false;
  const uint8_t b = c.p[c.at++];
  major = b >> 5;
  v = b & 31;
  if (v < 24) return true;
  unsigned count = v == 24 ? 1 : v == 25 ? 2 : v == 26 ? 4 : 0;
  if (!count || count > c.n - c.at) return false;
  v = 0;
  while (count--) v = (v << 8) | c.p[c.at++];
  return true;
}

bool uintValue(Cursor& c, uint32_t& v) {
  unsigned m;
  return head(c, m, v) && m == 0;
}

bool skip(Cursor& c, unsigned depth) {
  if (depth > 4 || c.at >= c.n) return false;
  if (c.p[c.at] == 0x9f) {  // a list of unstated length, closed by 0xff
    ++c.at;
    while (c.at < c.n && c.p[c.at] != 0xff)
      if (!skip(c, depth + 1)) return false;
    if (c.at >= c.n) return false;
    ++c.at;
    return true;
  }
  unsigned m;
  uint32_t v;
  if (!head(c, m, v)) return false;
  if (m == 0 || m == 1) return true;
  if (m == 2 || m == 3) {
    if (v > c.n - c.at) return false;
    c.at += v;
    return true;
  }
  if (m == 4 && v <= c.n - c.at) {
    while (v--)
      if (!skip(c, depth + 1)) return false;
    return true;
  }
  return false;
}
}  // namespace

size_t getFrame(uint16_t reg, uint8_t out[8]) {
  const uint8_t f[] = {0x05, 0x00, 0x81, 0x19, static_cast<uint8_t>(reg >> 8), static_cast<uint8_t>(reg)};
  memcpy(out, f, sizeof(f));
  return sizeof(f);
}

size_t setModeFrame(uint8_t mode, uint8_t out[8]) {
  const uint8_t f[] = {0x06, 0x00, 0x82, 0x19, 0x02, 0x00, 0x41, mode};
  memcpy(out, f, sizeof(f));
  return sizeof(f);
}

bool findValue(const uint8_t* frame, size_t n, uint8_t instance, uint16_t reg, uint8_t* out, size_t capacity,
               size_t* length) {
  if (!frame || !n || n > 512 || !out || !length) return false;
  Cursor c{frame, n, 0};
  size_t foundAt = 0, foundLen = 0;
  bool found = false;
  while (c.at < n) {
    uint32_t op, ins, key, value;
    unsigned m;
    if (!uintValue(c, op)) return false;
    if (op == 2) {
      if (!skip(c, 0)) return false;
      continue;
    }
    if (op != 7 && op != 8 && op != 9) return false;
    if (!uintValue(c, ins) || !uintValue(c, key)) return false;
    if (op == 8) {
      if (!head(c, m, value) || m != 2 || value > c.n - c.at) return false;
      if (ins == instance && key == reg) {
        found = true;
        foundAt = c.at;
        foundLen = value;
      }
      c.at += value;
    } else if (!skip(c, 0)) {
      return false;
    }
  }
  if (!found || foundLen > capacity) return false;
  memcpy(out, frame + foundAt, foundLen);
  *length = foundLen;
  return true;
}

bool sessionFrame(const uint8_t* frame, size_t n, uint32_t* devices, uint32_t* subscribed, uint8_t instance,
                  uint8_t subscribeTarget, uint16_t awaited, bool* rejected) {
  if (!frame || !n || n > 512) return false;
  Cursor c{frame, n, 0};
  uint32_t dev = 0, sub = 0;
  bool reject = false;
  while (c.at < n) {
    uint32_t op, ins, key, v;
    unsigned m;
    if (!uintValue(c, op)) return false;
    if (op == 2) {  // the list of devices: pairs of instance and kind
      const bool open = c.at < c.n && c.p[c.at] == 0x9f;
      uint32_t left = 0;
      if (open) ++c.at;
      else if (!head(c, m, left) || m != 4 || (left & 1)) return false;
      while (open ? c.at < c.n && c.p[c.at] != 0xff : left != 0) {
        if (!uintValue(c, ins) || !uintValue(c, v)) return false;
        if (ins < 24) dev |= 1u << ins;
        if (!open) left -= 2;
      }
      if (open) {
        if (c.at >= c.n) return false;
        ++c.at;
      }
    } else {
      if ((op != 7 && op != 8 && op != 9) || !uintValue(c, ins) || !uintValue(c, key)) return false;
      if (op == 8) {
        if (!skip(c, 0)) return false;
      } else {
        if (!head(c, m, v) || (m != 0 && m != 1)) return false;
        const bool ok = m == 0 && v == 0;
        if (op == 7 && key == 3 && subscribeTarget < 24 && (ins == 0 || ins == subscribeTarget)) {
          if (ok) sub |= 1u << subscribeTarget;
          else reject = true;
        }
        if (op == 9 && ins == instance && key == awaited && !ok) reject = true;
      }
    }
  }
  *devices |= dev;
  *subscribed |= sub;
  *rejected = *rejected || reject;
  return true;
}

bool Flow::init(const uint8_t* p, size_t n) {
  tx = 0;
  received = 0;
  failed = true;
  // Protocol byte, version (2 bytes), most chunks it will take, largest
  // message, chunk size (2 bytes). The first credits come separately.
  if (n < 7 || p[0] != 0 || !p[3] || p[4] < 8) return false;
  txLimit = p[3];
  failed = false;
  return true;
}

bool Flow::control(const uint8_t* p, size_t n) {
  if (!n) {
    failed = true;
    return false;
  }
  if (p[0] == 0xf7) failed = true;
  if (p[0] == 0xf9) {  // more credits, not a new total
    if (n != 2 || tx + p[1] > txLimit) failed = true;
    else tx += p[1];
  }
  return !failed;
}

bool Flow::takeTx() {
  if (failed || !tx) return false;
  --tx;
  return true;
}

void Flow::chunkReceived() {
  if (received == 128) failed = true;
  else ++received;
}

uint8_t Flow::creditsToReturn() {
  if (failed || received < 32) return 0;
  const uint8_t n = static_cast<uint8_t>(received);
  received = 0;
  return n;
}

}  // namespace victron::protect
