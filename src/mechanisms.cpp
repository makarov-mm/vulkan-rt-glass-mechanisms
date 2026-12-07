// The mechanisms: part geometry and kinematics.
//
// Conventions: every mechanism works in the world XY plane (X right, Y up)
// and faces +Z; parts are prisms extruded along Z. Glass parts never touch or
// overlap each other -- a small air gap keeps "entering" and "leaving" glass
// unambiguous for the ray tracer. Steel pins and shafts may pass through
// anything: an opaque surface simply ends the refraction chain.
#include "mechanism.h"

#include <array>
#include <cmath>
#include <format>
#include <numbers>

namespace {
constexpr double PI     = std::numbers::pi;
constexpr double TWO_PI = 2.0 * PI;

constexpr Vec3 STEEL{ 0.80f, 0.82f, 0.86f };
constexpr Vec3 CLEAR{ 0.93f, 0.97f, 1.00f };   // frame glass

constexpr float GAP      = 0.02f;    // air gap between glass parts (and above the breadboard)
constexpr float POST_Z0  = -1.50f;   // bearing posts stand behind the mechanism
constexpr float POST_Z1  = -1.05f;
constexpr float SHAFT_Z0 = -1.30f;   // shafts start inside the posts

// Angles accumulate in double; wrap before the float rotation matrix.
Mat3 rotZ(double angle) noexcept { return Mat3::rotation({ 0, 0, 1 }, static_cast<float>(std::remainder(angle, TWO_PI))); }
Mat3 axisAlongX() noexcept { return Mat3::rotation({ 0, 1, 0 }, static_cast<float>(0.5 * PI)); }   // local +Z -> world +X

// Construction-time helper: builds meshes and appends parts.
class Kit {
public:
    Kit(MeshBuilder& geometry, std::vector<Part>& parts) noexcept : g_(geometry), parts_(parts) {}

    MeshId prism(const Profile& outline, std::span<const Profile> holes, float z0, float z1) {
        g_.begin();
        g_.extrude(outline, holes, z0, z1);
        return g_.end();
    }
    MeshId prism(const Profile& outline, float z0, float z1) { return prism(outline, {}, z0, z1); }
    MeshId ring(const Profile& inner, const Profile& outer, float z0, float z1) {
        g_.begin();
        g_.extrudeRing(inner, outer, z0, z1);
        return g_.end();
    }
    MeshId gear(const GearSpec& spec, float bore, float z0, float z1) {
        const Profile outline = profile::gear(spec);
        return ring(profile::circleLike(outline, bore), outline, z0, z1);
    }
    MeshId cylinder(Vec2 center, float radius, float z0, float z1) {
        return prism(profile::circle(radius, 40, center), z0, z1);
    }

    std::size_t glass(MeshId mesh, const Vec3& tint, const Vec3& pos = {}, const Mat3& rot = {}) {
        parts_.push_back({ .mesh = mesh, .color = tint, .material = Material::Glass, .pos = pos, .rot = rot });
        return parts_.size() - 1;
    }
    std::size_t steel(MeshId mesh, const Vec3& pos = {}, const Mat3& rot = {}) {
        parts_.push_back({ .mesh = mesh, .color = STEEL, .material = Material::Solid, .reflectivity = 0.72f, .pos = pos, .rot = rot });
        return parts_.size() - 1;
    }

    // ---- The frame: glass posts on the breadboard carry the steel shafts ----
    void post(float x, float top) {
        g_.begin();
        g_.extrude(profile::rect(x - 0.34f, GAP, x + 0.34f, top), POST_Z0, POST_Z1);
        glass(g_.end(), CLEAR);
    }
    void shaft(Vec2 center, float radius, float z1) { steel(cylinder(center, radius, SHAFT_Z0, z1)); }

private:
    MeshBuilder&       g_;
    std::vector<Part>& parts_;
};

// Angle of gear B (zb teeth) that meshes with gear A (za teeth, at angle
// `a`), B's centre lying in direction `dir` from A's. Both outlines have
// tooth 0 on their local +X. A tooth of one must meet a gap of the other on
// the line of centres: measured in pitches from the nearest tooth, the two
// positions there add up to one half.
double meshedAngle(double a, int za, int zb, double dir) noexcept {
    return dir + PI - PI / zb + (dir - a) * za / zb;
}

// =============================================================================
//  Planetary gearset: sun, three planets on a carrier, internal ring gear.
//  Any one of the three coaxial members can be held.
// =============================================================================
class PlanetaryGearset final : public Mechanism {
public:
    explicit PlanetaryGearset(MeshBuilder& geometry) {
        Kit kit(geometry, parts_);
        constexpr float half = 0.25f;                          // gears span z = -half .. half
        constexpr Vec3  center{ CENTER.x, CENTER.y, 0.0f };

        const GearSpec sun{ .teeth = SUN, .mod = MODULE }, planet{ .teeth = PLANET, .mod = MODULE };
        const Profile  ringInner = profile::internalGear(RING, MODULE);
        const Profile  arms      = profile::lobed(0.75f, ORBIT + 0.34f, PLANETS);

        ring_ = kit.glass(kit.ring(ringInner, profile::circleLike(ringInner, 0.5f * MODULE * RING + 0.5f), -half, half),
                          { 0.80f, 0.90f, 1.00f }, center);
        sun_  = kit.glass(kit.gear(sun, 0.20f, -half, half), { 1.00f, 0.74f, 0.32f }, center);

        const MeshId planetMesh = kit.gear(planet, 0.16f, -half, half);   // one BLAS, three instances
        constexpr std::array<Vec3, PLANETS> tints{ { { 0.45f, 0.95f, 0.80f }, { 1.00f, 0.55f, 0.65f }, { 0.60f, 0.72f, 1.00f } } };
        for (int k = 0; k < PLANETS; ++k) planets_[k] = kit.glass(planetMesh, tints[k]);

        // The carrier sits behind the gears; its steel pins carry the planets.
        carrier_ = kit.glass(kit.ring(profile::circleLike(arms, 0.24f), arms, -0.62f, -0.38f), { 0.80f, 0.66f, 1.00f }, center);
        geometry.begin();
        for (int k = 0; k < PLANETS; ++k) {
            const float a = static_cast<float>(TWO_PI * k / PLANETS);
            geometry.extrude(profile::circle(0.11f, 32, { ORBIT * std::cos(a), ORBIT * std::sin(a) }), -0.66f, half + 0.08f);
        }
        pins_ = kit.steel(geometry.end(), center);

        kit.shaft(CENTER, 0.15f, half + 0.12f);
        kit.post(CENTER.x, CENTER.y + 0.5f);
        pose();
    }

    std::wstring_view name() const noexcept override { return L"Planetary gearset"; }

    void advance(double angle) override {
        switch (held_) {
        case Held::Ring:    sunAngle_ += angle; break;
        case Held::Carrier: sunAngle_ += angle; ringAngle_ -= angle * SUN / RING; break;
        case Held::Sun:     ringAngle_ += angle * (SUN + RING) / RING; break;   // `angle` turns the carrier
        }
        pose();
    }

    std::wstring_view variant() const noexcept override {
        return (held_ == Held::Ring) ? L"Held: ring" : (held_ == Held::Carrier) ? L"Held: carrier" : L"Held: sun";
    }
    void nextVariant() override {
        held_ = (held_ == Held::Ring) ? Held::Carrier : (held_ == Held::Carrier) ? Held::Sun : Held::Ring;
    }

    std::wstring status() const override {
        constexpr double zs = SUN, zr = RING;
        switch (held_) {
        case Held::Ring:    return std::format(L"sun drives carrier, {:.2f} : 1 reduction", 1.0 + zr / zs);
        case Held::Carrier: return std::format(L"sun drives ring, {:.2f} : 1 reversed", zr / zs);
        default:            return std::format(L"carrier drives ring, 1 : {:.2f} overdrive", 1.0 + zs / zr);
        }
    }

private:
    static constexpr int   SUN = 24, PLANET = 18, RING = 60, PLANETS = 3;
    static constexpr float MODULE = 0.085f;
    static constexpr float ORBIT  = 0.5f * MODULE * (SUN + PLANET);   // planet centres
    static constexpr Vec2  CENTER{ 0.0f, 3.35f };
    static_assert(RING == SUN + 2 * PLANET, "the planets must fit between sun and ring");
    static_assert((SUN + RING) % PLANETS == 0 && PLANET % 2 == 0, "equally spaced planets must mesh on both sides");

    enum class Held { Ring, Carrier, Sun };

    // Willis: sun * Zs + ring * Zr = carrier * (Zs + Zr). Sun and ring are the
    // state; the carrier follows, so the three can never drift apart.
    double carrierAngle() const noexcept { return (sunAngle_ * SUN + ringAngle_ * RING) / (SUN + RING); }

    void pose() noexcept {
        const double carrier = carrierAngle();
        parts_[sun_].rot     = rotZ(sunAngle_);
        parts_[ring_].rot    = rotZ(ringAngle_);
        parts_[carrier_].rot = parts_[pins_].rot = rotZ(carrier);
        for (int k = 0; k < PLANETS; ++k) {
            const double dir = carrier + TWO_PI * k / PLANETS;   // sun centre -> planet centre
            Part& p = parts_[planets_[k]];
            p.pos = { CENTER.x + ORBIT * static_cast<float>(std::cos(dir)), CENTER.y + ORBIT * static_cast<float>(std::sin(dir)), 0.0f };
            p.rot = rotZ(meshedAngle(sunAngle_, SUN, PLANET, dir));
        }
    }

    std::size_t sun_ = 0, ring_ = 0, carrier_ = 0, pins_ = 0;
    std::array<std::size_t, PLANETS> planets_{};
    double sunAngle_ = 0.0, ringAngle_ = 0.0;
    Held   held_ = Held::Ring;
};

// =============================================================================
//  Spur gear train: four gears in a zigzag, each driving the next.
// =============================================================================
class GearTrain final : public Mechanism {
public:
    explicit GearTrain(MeshBuilder& geometry) {
        Kit kit(geometry, parts_);
        constexpr float half = 0.25f;
        constexpr std::array<Vec3, COUNT> tints{ {
            { 1.00f, 0.74f, 0.32f }, { 0.55f, 0.78f, 1.00f }, { 1.00f, 0.55f, 0.65f }, { 0.50f, 0.95f, 0.72f } } };

        Vec2 center{ -4.0f, 2.2f };
        for (int i = 0; i < COUNT; ++i) {
            const GearSpec spec{ .teeth = TEETH[i], .mod = MODULE };
            if (i > 0) {
                const float d = 0.5f * MODULE * static_cast<float>(TEETH[i - 1] + TEETH[i]);
                center = center + Vec2{ std::cos(DIRECTION[i - 1]), std::sin(DIRECTION[i - 1]) } * d;
            }
            gears_[i] = kit.glass(kit.gear(spec, 0.20f, -half, half), tints[i], { center.x, center.y, 0.0f });
            kit.shaft(center, 0.15f, half + 0.12f);
            kit.post(center.x, center.y + 0.5f);
        }
        pose();
    }

    std::wstring_view name() const noexcept override { return L"Gear train"; }

    void advance(double angle) override {
        input_ += angle;
        pose();
    }

    std::wstring status() const override {
        return std::format(L"{}-{}-{}-{} teeth: output {:.2f} : 1 slower, idlers only flip the direction",
                           TEETH[0], TEETH[1], TEETH[2], TEETH[3], static_cast<double>(TEETH[COUNT - 1]) / TEETH[0]);
    }

private:
    static constexpr int   COUNT  = 4;
    static constexpr float MODULE = 0.13f;
    static constexpr std::array<int, COUNT>       TEETH{ 14, 30, 18, 24 };
    static constexpr std::array<float, COUNT - 1> DIRECTION{ 0.44f, -0.61f, 0.70f };   // centre i -> centre i+1, radians

    void pose() noexcept {
        double angle = input_;
        parts_[gears_[0]].rot = rotZ(angle);
        for (int i = 1; i < COUNT; ++i) {
            angle = meshedAngle(angle, TEETH[i - 1], TEETH[i], DIRECTION[i - 1]);
            parts_[gears_[i]].rot = rotZ(angle);
        }
    }

    std::array<std::size_t, COUNT> gears_{};
    double input_ = 0.0;
};

// =============================================================================
//  Slider-crank: flywheel, connecting rod, crosshead pin, piston in a
//  glass cylinder.
// =============================================================================
class SliderCrank final : public Mechanism {
public:
    explicit SliderCrank(MeshBuilder& geometry) {
        Kit kit(geometry, parts_);
        constexpr Vec3 origin{ AXIS.x, AXIS.y, 0.0f };

        // Flywheel with lightening holes (they make the rotation readable).
        std::vector<Profile> holes{ profile::circle(0.19f, 32) };
        for (int k = 0; k < 4; ++k) {
            const float a = static_cast<float>(PI / 4 + k * PI / 2);
            holes.push_back(profile::circle(0.30f, 28, { 0.80f * std::cos(a), 0.80f * std::sin(a) }));
        }
        flywheel_ = kit.glass(kit.prism(profile::circle(1.35f, 96), holes, -0.50f, -0.25f), { 0.55f, 0.78f, 1.00f }, origin);
        crankPin_ = kit.steel(kit.cylinder({ CRANK, 0.0f }, 0.09f, -0.52f, 0.17f), origin);

        const std::array<Profile, 2> eyes{ profile::circle(0.13f, 28), profile::circle(0.115f, 28, { ROD, 0.0f }) };
        rod_      = kit.glass(kit.prism(profile::link(ROD, 0.30f, 0.22f), eyes, -0.12f, 0.12f), { 1.00f, 0.74f, 0.32f });
        wristPin_ = kit.steel(kit.cylinder({}, 0.085f, -0.20f, 0.20f));

        // Piston rod, piston and cylinder lie along X: prisms turned on their side.
        pistonRod_ = kit.steel(kit.cylinder({}, 0.07f, 0.0f, PISTON_ROD), {}, axisAlongX());
        piston_    = kit.glass(kit.cylinder({}, 0.62f, 0.0f, PISTON), { 1.00f, 0.55f, 0.65f }, {}, axisAlongX());

        const float   minPin   = ROD - CRANK, maxPin = ROD + CRANK;   // wrist pin travel, from the crank axis
        const float   bore0    = AXIS.x + minPin + PISTON_ROD - 0.25f;
        const float   bore1    = AXIS.x + maxPin + PISTON_ROD + PISTON + 0.25f;
        const Profile liner    = profile::circle(0.68f, 64);
        kit.glass(kit.ring(liner, profile::circleLike(liner, 0.86f), 0.0f, bore1 - bore0),
                  { 0.80f, 0.95f, 0.90f }, { bore0, AXIS.y, 0.0f }, axisAlongX());
        kit.glass(kit.prism(profile::rect(bore0 + 0.45f, GAP, bore1 - 0.45f, AXIS.y - 0.86f - GAP), -0.55f, 0.55f), CLEAR);

        kit.shaft(AXIS, 0.15f, -0.22f);
        kit.post(AXIS.x, AXIS.y + 0.5f);
        pose();
    }

    std::wstring_view name() const noexcept override { return L"Slider-crank"; }

    void advance(double angle) override {
        angle_ += angle;
        pose();
    }

    std::wstring status() const override {
        return std::format(L"crank {:.1f}, rod {:.1f}: stroke {:.1f}, rotation to reciprocation", CRANK, ROD, 2.0f * CRANK);
    }

private:
    static constexpr Vec2  AXIS{ -2.4f, 2.0f };   // crank shaft
    static constexpr float CRANK = 0.9f, ROD = 3.0f, PISTON_ROD = 1.3f, PISTON = 0.7f;

    void pose() noexcept {
        const auto c = static_cast<float>(std::cos(angle_)), s = static_cast<float>(std::sin(angle_));
        const Vec3 pin{ AXIS.x + CRANK * c, AXIS.y + CRANK * s, 0.0f };
        // The wrist pin stays on the cylinder axis, one rod length from the crank pin.
        const Vec3 wrist{ pin.x + std::sqrt(ROD * ROD - CRANK * CRANK * s * s), AXIS.y, 0.0f };

        parts_[flywheel_].rot = parts_[crankPin_].rot = rotZ(angle_);
        parts_[rod_].pos = pin;
        parts_[rod_].rot = rotZ(std::atan2(wrist.y - pin.y, wrist.x - pin.x));
        parts_[wristPin_].pos = parts_[pistonRod_].pos = wrist;
        parts_[piston_].pos = wrist + Vec3{ PISTON_ROD, 0.0f, 0.0f };
    }

    std::size_t flywheel_ = 0, crankPin_ = 0, rod_ = 0, wristPin_ = 0, pistonRod_ = 0, piston_ = 0;
    double angle_ = 0.6;
};

// =============================================================================
//  Geneva drive: continuous rotation in, one 60 degree step per turn out.
// =============================================================================
class GenevaDrive final : public Mechanism {
public:
    explicit GenevaDrive(MeshBuilder& geometry) {
        Kit kit(geometry, parts_);
        constexpr float half = 0.20f;
        const float crank = SPEC.crankRadius();
        const Vec2  wheelAxis{ DRIVER.x + SPEC.centerDistance, DRIVER.y };
        constexpr Vec3 driver{ DRIVER.x, DRIVER.y, 0.0f };
        const Profile bore = profile::circle(0.20f, 32);

        // Wheel: slots and locking arcs, plus a ring of small holes.
        std::vector<Profile> wheelHoles{ bore };
        for (int k = 0; k < SPEC.slots; ++k) {
            const float a = static_cast<float>((2 * k + 1) * PI / SPEC.slots);
            wheelHoles.push_back(profile::circle(0.24f, 24, { 0.88f * std::cos(a), 0.88f * std::sin(a) }));
        }
        wheel_ = kit.glass(kit.prism(profile::genevaWheel(SPEC), wheelHoles, -half, half),
                           { 0.55f, 0.95f, 0.78f }, { wheelAxis.x, wheelAxis.y, 0.0f });

        // Driver: a plate behind the wheel carries the pin; the locking disc
        // on it runs in the wheel's plane.
        std::vector<Profile> plateHoles{ bore };
        for (int k = 0; k < 5; ++k) {
            const float a = static_cast<float>((2 * k + 1) * PI / 5);
            plateHoles.push_back(profile::circle(0.36f, 28, { 1.15f * std::cos(a), 1.15f * std::sin(a) }));
        }
        const std::array<Profile, 1> lockHoles{ bore };
        plate_ = kit.glass(kit.prism(profile::circle(crank + 0.35f, 96), plateHoles, -0.62f, -0.30f), { 0.60f, 0.72f, 1.00f }, driver);
        lock_  = kit.glass(kit.prism(profile::genevaLock(SPEC), lockHoles, -half, half), { 1.00f, 0.74f, 0.32f }, driver);
        pin_   = kit.steel(kit.cylinder({ crank, 0.0f }, SPEC.pinRadius, -0.64f, half + 0.05f), driver);

        kit.shaft(DRIVER, 0.15f, half + 0.12f);
        kit.shaft(wheelAxis, 0.15f, half + 0.12f);
        kit.post(DRIVER.x, DRIVER.y + 0.5f);
        kit.post(wheelAxis.x, wheelAxis.y + 0.5f);
        pose();
    }

    std::wstring_view name() const noexcept override { return L"Geneva drive"; }

    void advance(double angle) override {
        angle_ += angle;
        pose();
    }

    std::wstring status() const override {
        return std::format(L"{} slots: one {} degree step per turn, locked in between", SPEC.slots, 360 / SPEC.slots);
    }

private:
    static constexpr GenevaSpec SPEC{};
    static constexpr Vec2       DRIVER{ -2.2f, 3.3f };

    void pose() noexcept {
        const double step  = TWO_PI / SPEC.slots;
        const double turns = std::floor((angle_ + PI) / TWO_PI);
        const double local = angle_ - TWO_PI * turns;   // pin angle from the line of centres, -pi .. pi

        // While the pin is inside a slot the slot points at it; before and
        // after, the wheel rests half a step either side of the line of centres.
        double swing = -std::copysign(0.5 * step, local);
        if (std::abs(local) < 0.5 * PI - 0.5 * step) {
            const double r = SPEC.crankRadius();
            swing = std::remainder(std::atan2(r * std::sin(local), r * std::cos(local) - SPEC.centerDistance) - PI, TWO_PI);
        }
        parts_[plate_].rot = parts_[lock_].rot = parts_[pin_].rot = rotZ(angle_);
        parts_[wheel_].rot = rotZ(PI + swing - turns * step);
    }

    std::size_t wheel_ = 0, plate_ = 0, lock_ = 0, pin_ = 0;
    double angle_ = 0.0;
};
} // namespace

std::vector<std::unique_ptr<Mechanism>> buildMechanisms(MeshBuilder& geometry) {
    std::vector<std::unique_ptr<Mechanism>> m;
    m.push_back(std::make_unique<PlanetaryGearset>(geometry));
    m.push_back(std::make_unique<GearTrain>(geometry));
    m.push_back(std::make_unique<SliderCrank>(geometry));
    m.push_back(std::make_unique<GenevaDrive>(geometry));
    return m;
}
