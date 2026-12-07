#pragma once
#include <vector>

// -----------------------------------------------------------------------------
//  2D outlines of machine parts. A profile is a closed loop of points in
//  counter-clockwise order (the last point connects back to the first);
//  MeshBuilder extrudes it into a prism.
// -----------------------------------------------------------------------------
struct Vec2 {
    float x = 0.0f, y = 0.0f;
};
[[nodiscard]] constexpr Vec2 operator+(Vec2 a, Vec2 b) noexcept { return { a.x + b.x, a.y + b.y }; }
[[nodiscard]] constexpr Vec2 operator-(Vec2 a, Vec2 b) noexcept { return { a.x - b.x, a.y - b.y }; }
[[nodiscard]] constexpr Vec2 operator*(Vec2 a, float s) noexcept { return { a.x * s, a.y * s }; }

using Profile = std::vector<Vec2>;

// Involute spur gear, 20 degree pressure angle. Lengths other than `mod`
// are in units of the module.
struct GearSpec {
    int   teeth    = 24;
    float mod      = 0.1f;    // module: pitch diameter / teeth
    float addendum = 1.0f;    // tooth height above the pitch circle
    float dedendum = 1.25f;   // depth below it
    float backlash = 0.10f;   // thinning of the tooth at the pitch circle

    [[nodiscard]] constexpr float pitchRadius() const noexcept { return 0.5f * mod * static_cast<float>(teeth); }
    [[nodiscard]] constexpr float tipRadius()   const noexcept { return pitchRadius() + addendum * mod; }
};

// External Geneva drive: a crank pin indexes the wheel by one slot per turn,
// a locking disc holds it in between.
struct GenevaSpec {
    int   slots          = 6;
    float centerDistance = 3.4f;
    float pinRadius      = 0.14f;
    float lockRadius     = 1.25f;   // locking disc on the driver
    float clearance      = 0.03f;

    [[nodiscard]] float crankRadius() const noexcept;   // pin circle on the driver
    [[nodiscard]] float wheelRadius() const noexcept;
};

namespace profile {

[[nodiscard]] Profile circle(float radius, int segments, Vec2 center = {});
[[nodiscard]] Profile rect(float x0, float y0, float x1, float y1);

// Convex hull of a circle r0 at the origin and a circle r1 at (length, 0):
// a connecting-rod blank.
[[nodiscard]] Profile link(float length, float r0, float r1, int segments = 28);

// Smooth blob with `lobes` rounded arms reaching rMax, the first one on +X.
[[nodiscard]] Profile lobed(float rMin, float rMax, int lobes, int segments = 180);

// External gear outline; tooth 0 is centred on +X.
[[nodiscard]] Profile gear(const GearSpec& spec);

// Inner outline of an internal (ring) gear that meshes with external gears of
// the same module; inward tooth 0 is centred on +X.
[[nodiscard]] Profile internalGear(int teeth, float mod, float backlash = 0.10f);

// A circle whose points sit at the polar angles of `like` (see MeshBuilder::extrudeRing).
[[nodiscard]] Profile circleLike(const Profile& like, float radius);

// Geneva wheel; slot 0 opens towards +X.
[[nodiscard]] Profile genevaWheel(const GenevaSpec& spec);
// Locking disc of the driver; the relief for the wheel tips faces +X (the pin side).
[[nodiscard]] Profile genevaLock(const GenevaSpec& spec);

[[nodiscard]] Profile rotated(Profile p, float angle);

} // namespace profile
