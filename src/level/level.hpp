#pragma once
// Caravan levelling from the direction of "up" that a motion sensor reports.
// No hardware in here.
#include <string>

namespace level {

// The direction of up as the board sees it, in any unit: x towards the
// screen's right edge, y towards its top edge, z out of the front of the
// screen. A board lying face up on a level table reads (0, 0, 1).
struct Vec3 {
  float x = 0, y = 0, z = 0;
};

// How the board is sitting. Either way the screen's right edge points at the
// front of the van: lying on its back, or standing on its base with the
// screen facing the van's right-hand side.
enum class Posture { Flat, Standing };

// Flat when up is within about 30 degrees of straight out of the screen and
// standing beyond about 40; in between it stays as it was, so a board near
// the boundary does not flicker between the two.
Posture detectPosture(const Vec3& up, Posture previous);

// Degrees. Pitch is positive with the front of the van high, roll with its
// left side high.
struct Tilt {
  float pitch = 0, roll = 0;
};

// A standing board leans back on its base, which shows up as roll; the saved
// zero takes it out.
Tilt tilt(const Vec3& up, Posture posture);
// The tilt relative to a saved zero, wrapped to within half a turn.
Tilt relativeTo(const Tilt& t, const Tilt& zero);

// Smooths the sensor's noise: each new sample moves the average a fraction of
// the way towards it.
class Smoother {
 public:
  explicit Smoother(float fraction = 0.15f) : m_fraction(fraction) {}
  void reset() { m_seeded = false; }
  Vec3 add(const Vec3& sample);

 private:
  float m_fraction;
  bool m_seeded = false;
  Vec3 m_value;
};

// One decimal place without a sign, e.g. "1.8"; "0.0" for anything that
// rounds to it.
std::string formatDegrees(float degrees);
// Which end is high, or "Level" when it rounds to 0.0.
const char* pitchText(float pitch);
const char* rollText(float roll);
// What the number rounds to, in tenths of a degree, signed.
int tenths(float degrees);

}  // namespace level
