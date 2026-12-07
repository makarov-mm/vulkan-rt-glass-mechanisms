#pragma once
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "mat3.h"
#include "mesh_builder.h"
#include "vec3.h"

// Material ids as the shaders see them (MAT_* in shaders/payload.glsl).
enum class Material : uint32_t {
    Solid = 1,   // diffuse, with an optional mirror share
    Glass = 2,
    Lamp  = 3,   // the key light: the one emitter the renderers sample directly
    Panel = 4,   // any other emitter (ceiling lights): found by the paths themselves
};

// Procedural surface patterns of solid materials (PATTERN_* in shaders/payload.glsl).
enum class Pattern : uint32_t {
    None  = 0,
    Holes = 1,   // optical breadboard: threaded holes on a square grid (upward faces)
    Tiles = 2,   // square tiles with grout lines
    Wall  = 3,   // tiles up to a wainscot height, paint above
};

// One rigid part: a mesh (one BLAS) placed by a TLAS instance. Moving parts
// are re-posed every frame; the geometry itself never changes.
struct Part {
    MeshId   mesh = 0;
    Vec3     color{ 1, 1, 1 };               // glass tint or surface albedo
    Material material     = Material::Glass;
    float    reflectivity = 0.0f;            // mirror share of solid surfaces
    float    emission     = 0.0f;            // radiance of a Panel (HDR)
    Pattern  pattern      = Pattern::None;
    float    patternScale = 1.0f;            // grid pitch of the pattern, world units
    Vec3     pos;
    Mat3     rot;
};

// -----------------------------------------------------------------------------
//  A mechanism: its parts and the kinematics that pose them.
//
//  The state is a set of shaft angles driven by one input; every pose is a
//  closed-form function of those angles, so parts cannot drift apart however
//  long the animation runs.
// -----------------------------------------------------------------------------
class Mechanism {
public:
    virtual ~Mechanism() = default;

    [[nodiscard]] virtual std::wstring_view name() const noexcept = 0;

    // Turns the input shaft by `angle` radians and re-poses the moving parts.
    virtual void advance(double angle) = 0;

    // Some mechanisms have variants (which member of a planetary set is held).
    // The label names the current one; it is empty when there are none.
    [[nodiscard]] virtual std::wstring_view variant() const noexcept { return {}; }
    virtual void nextVariant() {}

    // One line for the title bar: what is driving what, and the ratio.
    [[nodiscard]] virtual std::wstring status() const = 0;

    [[nodiscard]] std::span<const Part> parts() const noexcept { return parts_; }

protected:
    std::vector<Part> parts_;
};

// Builds every mechanism; their meshes go into `geometry`.
[[nodiscard]] std::vector<std::unique_ptr<Mechanism>> buildMechanisms(MeshBuilder& geometry);
