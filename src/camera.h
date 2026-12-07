#pragma once
#include "mat4.h"
#include "vec3.h"

// -----------------------------------------------------------------------------
//  Orbit camera around ORBIT_CENTER (mouse drag + wheel).
// -----------------------------------------------------------------------------
class OrbitCamera {
public:
    void orbit(float dYaw, float dPitch) noexcept;
    void zoom(float wheelSteps) noexcept;

    [[nodiscard]] Vec3 eye()     const noexcept;
    [[nodiscard]] Vec3 forward() const noexcept;   // unit, eye -> orbit centre
    [[nodiscard]] Vec3 right()   const noexcept;   // unit, screen +x

    // Matrices uploaded to the shaders (camera-to-world and clip-to-camera).
    [[nodiscard]] Mat4 viewInverse() const noexcept;
    [[nodiscard]] static Mat4 projInverse() noexcept;

private:
    float yaw_   = 1.36f;   // in front of the mechanism (+Z), a little to the right
    float pitch_ = 0.36f;
    float dist_  = 11.0f;
};
