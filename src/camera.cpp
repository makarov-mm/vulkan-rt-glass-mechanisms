#include "camera.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "config.h"

namespace {
constexpr Vec3  WORLD_UP{ 0.0f, 1.0f, 0.0f };
constexpr float ASPECT    = static_cast<float>(WIDTH) / static_cast<float>(HEIGHT);
constexpr float MAX_PITCH = 1.5f;   // ~86 degrees, keeps lookAt away from the pole
constexpr float MIN_PITCH = 0.02f;  // stay above the bench
constexpr float MIN_DIST  = 4.0f;
constexpr float MAX_DIST  = 30.0f;

// tan(fovY / 2), the half-height of the image plane at unit distance.
float tanHalfFov() noexcept {
    static const float t = std::tan(FOV_Y_DEG * std::numbers::pi_v<float> / 360.0f);
    return t;
}
} // namespace

void OrbitCamera::orbit(float dYaw, float dPitch) noexcept {
    yaw_  += dYaw;
    pitch_ = std::clamp(pitch_ + dPitch, MIN_PITCH, MAX_PITCH);
}

void OrbitCamera::zoom(float wheelSteps) noexcept {
    dist_ = std::clamp(dist_ * std::pow(0.9f, wheelSteps), MIN_DIST, MAX_DIST);
}

Vec3 OrbitCamera::eye() const noexcept {
    const float cp = std::cos(pitch_);
    return ORBIT_CENTER + Vec3{ cp * std::cos(yaw_), std::sin(pitch_), cp * std::sin(yaw_) } * dist_;
}

Vec3 OrbitCamera::forward() const noexcept { return (ORBIT_CENTER - eye()).normalize(); }
Vec3 OrbitCamera::right()   const noexcept { return forward().cross(WORLD_UP).normalize(); }

// Inverse of a right-handed lookAt: the columns are the camera basis and eye.
Mat4 OrbitCamera::viewInverse() const noexcept {
    const Vec3 f = forward(), s = right(), u = s.cross(f), e = eye();
    Mat4 r;
    r.m = { s.x,  s.y,  s.z,  0.0f,
            u.x,  u.y,  u.z,  0.0f,
           -f.x, -f.y, -f.z,  0.0f,
            e.x,  e.y,  e.z,  1.0f };
    return r;
}

// Analytic inverse of the Vulkan perspective matrix (y flipped, depth 0..1):
//   P = [ 1/(a*t) 0 0 0 | 0 -1/t 0 0 | 0 0 c -1 | 0 0 d 0 ]  (columns)
// with c = far / (near - far), d = -far * near / (far - near).
Mat4 OrbitCamera::projInverse() noexcept {
    const float t = tanHalfFov();
    const float c = Z_FAR / (Z_NEAR - Z_FAR);
    const float d = -(Z_FAR * Z_NEAR) / (Z_FAR - Z_NEAR);
    Mat4 r;
    r.m = { ASPECT * t, 0.0f, 0.0f,     0.0f,
            0.0f,       -t,   0.0f,     0.0f,
            0.0f,       0.0f, 0.0f,     1.0f / d,
            0.0f,       0.0f, -1.0f,    c / d };
    return r;
}
