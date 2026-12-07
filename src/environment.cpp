// The laboratory. One world unit is about 5 cm: the breadboard holes sit on
// the usual 25 mm grid, the bench is 90 cm high, the room 2.5 m.
#include "environment.h"

#include <cmath>
#include <numbers>

#include "config.h"

namespace {
constexpr float FLOOR_Y   = -16.0f;
constexpr float CEILING_Y = 34.0f;
constexpr float ROOM_X    = 50.0f;                   // side walls at +-ROOM_X
constexpr float ROOM_Z0   = -40.0f, ROOM_Z1 = 45.0f;   // back and front walls
constexpr float BOARD_H   = 0.3f;                    // breadboard thickness; its top is y = 0
constexpr float GAP       = 0.02f;                   // air gap under and between glass parts

constexpr Vec3 STEEL{ 0.62f, 0.64f, 0.67f };
constexpr Vec3 EPOXY{ 0.10f, 0.11f, 0.12f };       // bench tops
constexpr Vec3 GLASSWARE{ 0.95f, 0.98f, 1.00f };

// The look of an opaque surface; mesh and placement are filled in later.
Part matte(const Vec3& color, float reflectivity = 0.0f, Pattern pattern = Pattern::None, float patternScale = 1.0f) {
    return { .color = color, .material = Material::Solid, .reflectivity = reflectivity, .pattern = pattern, .patternScale = patternScale };
}

class Lab {
public:
    Lab(MeshBuilder& geometry, std::vector<Part>& parts) noexcept : g_(geometry), parts_(parts) {}

    void room() {
        const float w = 2.0f * ROOM_X, d = ROOM_Z1 - ROOM_Z0, h = CEILING_Y - FLOOR_Y;
        const Vec3  corner{ -ROOM_X, FLOOR_Y, ROOM_Z0 };

        // Floor: large grey tiles. Ceiling: plain white.
        surface(corner, { w, 0, 0 }, { 0, 0, d }, { 0, 1, 0 },
                matte({ 0.50f, 0.52f, 0.55f }, 0.08f, Pattern::Tiles, 12.0f));
        surface({ -ROOM_X, CEILING_Y, ROOM_Z0 }, { w, 0, 0 }, { 0, 0, d }, { 0, -1, 0 }, matte({ 0.86f, 0.86f, 0.84f }));

        // Walls: white tiles up to a wainscot, paint above (the shader draws the line).
        const Part wall = matte({ 0.90f, 0.91f, 0.90f }, 0.05f, Pattern::Wall, 3.0f);
        surface(corner, { w, 0, 0 }, { 0, h, 0 }, { 0, 0, 1 }, wall);
        surface({ -ROOM_X, FLOOR_Y, ROOM_Z1 }, { w, 0, 0 }, { 0, h, 0 }, { 0, 0, -1 }, wall);
        surface(corner, { 0, 0, d }, { 0, h, 0 }, { 1, 0, 0 }, wall);
        surface({ ROOM_X, FLOOR_Y, ROOM_Z0 }, { 0, 0, d }, { 0, h, 0 }, { -1, 0, 0 }, wall);

        // Two ceiling light panels along the room.
        // (The path tracer samples them directly: their placement lives in config.h.)
        const Part panel{ .color = PANEL_COLOR, .material = Material::Panel, .emission = PANEL_EMISSION };
        for (const float x : PANEL_X)
            surface({ x, PANEL_Y, PANEL_Z }, { PANEL_WIDTH, 0, 0 }, { 0, 0, PANEL_LENGTH }, { 0, -1, 0 }, panel);
    }

    void bench() {
        // Optical breadboard: anodised aluminium with a grid of threaded holes.
        box({ -11.5f, -BOARD_H, -6.0f }, { 11.5f, 0.0f, 5.5f },
            matte({ 0.50f, 0.52f, 0.54f }, 0.15f, Pattern::Holes, 0.5f));

        // Bench top (dark epoxy resin) on steel legs.
        constexpr float top = -BOARD_H, slab = 0.7f;
        box({ -15.0f, top - slab, -8.5f }, { 15.0f, top, 8.0f }, matte(EPOXY, 0.06f));
        for (const float x : { -13.8f, 12.8f })
            for (const float z : { -7.3f, 5.8f })
                box({ x, FLOOR_Y, z }, { x + 1.0f, top - slab, z + 1.0f }, matte(STEEL, 0.30f));
    }

    // The key light: a bulb on an arm, held by a stand at the back of the breadboard.
    void lamp() {
        constexpr Vec3 foot{ -10.0f, 0.0f, -4.5f };
        constexpr float poleTop = 11.0f;
        const Part steel = matte(STEEL, 0.45f);

        g_.begin();
        g_.sphere(LIGHT_RADIUS);
        parts_.push_back({ .mesh = g_.end(), .color = LIGHT_COLOR, .material = Material::Lamp, .pos = LIGHT_POS });

        // Base and pole in one piece; a socket on top of the bulb.
        solid({ { 0, 0 }, { 1.3f, 0 }, { 1.3f, 0.25f }, { 0.14f, 0.25f }, { 0.14f, poleTop }, { 0, poleTop } }, foot, steel);
        const float r = LIGHT_RADIUS;
        solid({ { 0, 0.8f * r }, { 0.5f, 0.8f * r }, { 0.5f, r + 0.45f }, { 0, r + 0.45f } }, LIGHT_POS, steel);

        // The arm: a rod along local Z, turned to point from the pole to the socket.
        const Vec3  from = foot + Vec3{ 0.0f, poleTop - 0.2f, 0.0f };
        const Vec3  span = LIGHT_POS + Vec3{ 0.0f, r + 0.3f, 0.0f } - from;
        const float len  = span.length();
        const Vec3  dir  = span / len;
        g_.begin();
        g_.extrude(profile::circle(0.12f, 24), 0.0f, len);
        parts_.push_back(placed(steel, g_.end(), from,
                                Mat3::rotation(Vec3{ 0, 0, 1 }.cross(dir), std::acos(dir.z))));
    }

    void glassware() {
        constexpr float t = 0.08f;   // wall thickness

        // Beaker.
        {
            constexpr Vec3  at{ 8.3f, GAP, -3.2f };
            constexpr float r = 1.05f, h = 2.6f, level = 1.5f;
            glass({ { 0, 0 }, { r, 0 }, { r, h }, { r - t, h }, { r - t, t }, { 0, t } }, at, GLASSWARE);
            liquid(r - t - GAP, r - t - GAP, t + GAP, level, at, { 0.35f, 0.60f, 1.00f });
        }
        // Erlenmeyer flask: a cone under a straight neck.
        {
            constexpr Vec3  at{ -7.6f, GAP, -1.2f };
            constexpr float base = 1.25f, neck = 0.38f, shoulder = 2.3f, h = 3.2f, inner = base - 1.3f * t;
            glass({ { 0, 0 }, { base, 0 }, { base, 0.15f }, { neck, shoulder }, { neck, h }, { neck - t, h },
                    { neck - t, shoulder }, { inner, 0.22f }, { inner, 0.10f }, { 0, 0.10f } }, at, GLASSWARE);
            constexpr float y0 = 0.24f, level = 1.0f;
            const float atLevel = inner + (neck - t - inner) * (level - 0.22f) / (shoulder - 0.22f);
            liquid(inner - 0.03f, atLevel - 0.03f, y0, level, at, { 1.00f, 0.62f, 0.22f });
        }
        // Measuring cylinder on a foot.
        {
            constexpr Vec3  at{ 10.0f, GAP, -0.8f };
            constexpr float r = 0.42f, foot = 0.85f, h = 3.6f, level = 2.2f;
            glass({ { 0, 0 }, { foot, 0 }, { foot, 0.12f }, { r, 0.12f }, { r, h }, { r - t, h }, { r - t, 0.12f + t }, { 0, 0.12f + t } },
                  at, GLASSWARE);
            liquid(r - t - GAP, r - t - GAP, 0.12f + t + GAP, level, at, { 0.45f, 0.95f, 0.62f });
        }
    }

    // What makes the room a room: a counter with wall cabinets along the back wall.
    void furniture() {
        constexpr float z0 = ROOM_Z0 + 0.05f;
        const Part laminate = matte({ 0.80f, 0.82f, 0.84f }, 0.04f);
        box({ -45.0f, FLOOR_Y, z0 }, { 45.0f, 1.0f, -29.0f }, laminate);
        box({ -45.5f, 1.0f, z0 }, { 45.5f, 1.8f, -28.5f }, matte(EPOXY, 0.06f));
        for (const float x : { -44.0f, -14.0f, 16.0f })
            box({ x, 14.0f, z0 }, { x + 28.0f, 26.0f, -34.0f }, laminate);

        // Instruments on the counter.
        box({ -22.0f, 1.8f, -38.0f }, { -13.0f, 6.6f, -32.5f }, matte({ 0.42f, 0.50f, 0.60f }, 0.05f));
        box({ 9.0f, 1.8f, -38.5f }, { 20.0f, 5.2f, -32.0f }, matte({ 0.80f, 0.77f, 0.70f }, 0.05f));
    }

private:
    static Part placed(Part look, MeshId mesh, const Vec3& pos = {}, const Mat3& rot = {}) {
        look.mesh = mesh;
        look.pos  = pos;
        look.rot  = rot;
        return look;
    }

    // `look` carries colour, material and pattern; the mesh is filled in.
    void surface(const Vec3& origin, const Vec3& u, const Vec3& v, const Vec3& normal, const Part& look) {
        g_.begin();
        g_.rectangle(origin, u, v, normal);
        parts_.push_back(placed(look, g_.end()));
    }
    void box(const Vec3& lo, const Vec3& hi, const Part& look) {
        g_.begin();
        g_.extrude(profile::rect(lo.x, lo.y, hi.x, hi.y), lo.z, hi.z);
        parts_.push_back(placed(look, g_.end()));
    }
    // Solid of revolution standing at `at`.
    void solid(const Profile& outline, const Vec3& at, const Part& look) {
        g_.begin();
        g_.revolve(outline);
        parts_.push_back(placed(look, g_.end(), at));
    }
    void glass(const Profile& outline, const Vec3& at, const Vec3& tint) {
        g_.begin();
        g_.revolve(outline);
        parts_.push_back({ .mesh = g_.end(), .color = tint, .material = Material::Glass, .pos = at });
    }
    // A liquid is tinted glass too: a body of revolution that stops short of
    // its vessel, so the two never share a surface.
    void liquid(float r0, float r1, float y0, float y1, const Vec3& at, const Vec3& tint) {
        glass({ { 0, y0 }, { r0, y0 }, { r1, y1 }, { 0, y1 } }, at, tint);
    }

    MeshBuilder&       g_;
    std::vector<Part>& parts_;
};
} // namespace

std::vector<Part> buildEnvironment(MeshBuilder& geometry) {
    std::vector<Part> parts;
    Lab lab(geometry, parts);
    lab.room();
    lab.bench();
    lab.lamp();
    lab.glassware();
    lab.furniture();
    return parts;
}
