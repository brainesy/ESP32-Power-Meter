#include "level/level.hpp"

#include <cmath>
#include <cstdio>

namespace level {

namespace {
constexpr float DEG = 57.29578f;
float wrap(float d) {
  while (d > 180.0f) d -= 360.0f;
  while (d < -180.0f) d += 360.0f;
  return d;
}
}  // namespace

Posture detectPosture(const Vec3& up, Posture previous) {
  const float len = std::sqrt(up.x * up.x + up.y * up.y + up.z * up.z);
  if (len <= 0.0f) return previous;
  const float share = std::fabs(up.z) / len;  // cosine of the angle from flat
  if (share > 0.87f) return Posture::Flat;
  if (share < 0.77f) return Posture::Standing;
  return previous;
}

Tilt tilt(const Vec3& up, Posture posture) {
  Tilt t;
  if (posture == Posture::Flat) {
    // Front is +x and the van's left is +y.
    t.pitch = std::atan2(up.x, up.z) * DEG;
    t.roll = std::atan2(up.y, up.z) * DEG;
  } else {
    // Front is +x, and the screen (+z) faces the van's right.
    t.pitch = std::atan2(up.x, std::sqrt(up.y * up.y + up.z * up.z)) * DEG;
    t.roll = -std::atan2(up.z, up.y) * DEG;
  }
  return t;
}

Tilt relativeTo(const Tilt& t, const Tilt& zero) { return {wrap(t.pitch - zero.pitch), wrap(t.roll - zero.roll)}; }

Vec3 Smoother::add(const Vec3& s) {
  if (!m_seeded) {
    m_value = s;
    m_seeded = true;
  } else {
    m_value.x += (s.x - m_value.x) * m_fraction;
    m_value.y += (s.y - m_value.y) * m_fraction;
    m_value.z += (s.z - m_value.z) * m_fraction;
  }
  return m_value;
}

int tenths(float degrees) { return static_cast<int>(std::lround(degrees * 10.0f)); }

std::string formatDegrees(float degrees) {
  const int t = std::abs(tenths(degrees));
  char buf[16];
  snprintf(buf, sizeof(buf), "%d.%d", t / 10, t % 10);
  return buf;
}

const char* pitchText(float pitch) {
  const int t = tenths(pitch);
  return t == 0 ? "Level" : (t > 0 ? "Front high" : "Rear high");
}

const char* rollText(float roll) {
  const int t = tenths(roll);
  return t == 0 ? "Level" : (t > 0 ? "Left high" : "Right high");
}

}  // namespace level
