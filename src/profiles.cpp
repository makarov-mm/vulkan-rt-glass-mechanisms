#include "profiles.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace {
constexpr float PI     = std::numbers::pi_v<float>;
constexpr float TWO_PI = 2.0f * PI;

Vec2 polar(float r, float angle) noexcept { return { r * std::cos(angle), r * std::sin(angle) }; }

constexpr float mix(float a, float b, int i, int n) noexcept {
    return a + (b - a) * static_cast<float>(i) / static_cast<float>(n);
}
} // namespace

float GenevaSpec::crankRadius() const noexcept { return centerDistance * std::sin(PI / static_cast<float>(slots)); }
float GenevaSpec::wheelRadius() const noexcept { return centerDistance * std::cos(PI / static_cast<float>(slots)); }

namespace profile {

Profile circle(float radius, int segments, Vec2 center) {
    Profile p;
    p.reserve(static_cast<std::size_t>(segments));
    for (int i = 0; i < segments; ++i) p.push_back(center + polar(radius, mix(0.0f, TWO_PI, i, segments)));
    return p;
}

Profile rect(float x0, float y0, float x1, float y1) {
    return { { x0, y0 }, { x1, y0 }, { x1, y1 }, { x0, y1 } };
}

Profile link(float length, float r0, float r1, int segments) {
    // The common tangents touch both circles at the polar angle +-beta.
    const float beta = std::acos(std::clamp((r0 - r1) / length, -1.0f, 1.0f));
    Profile p;
    for (int i = 0; i <= segments; ++i) p.push_back(Vec2{ length, 0.0f } + polar(r1, mix(-beta, beta, i, segments)));
    for (int i = 0; i <= segments; ++i) p.push_back(polar(r0, mix(beta, TWO_PI - beta, i, segments)));
    return p;
}

Profile lobed(float rMin, float rMax, int lobes, int segments) {
    Profile p;
    p.reserve(static_cast<std::size_t>(segments));
    for (int i = 0; i < segments; ++i) {
        const float a = mix(0.0f, TWO_PI, i, segments);
        const float t = 0.5f + 0.5f * std::cos(static_cast<float>(lobes) * a);
        p.push_back(polar(rMin + (rMax - rMin) * std::pow(t, 1.5f), a));
    }
    return p;
}

Profile gear(const GearSpec& s) {
    constexpr float PRESSURE_ANGLE = 20.0f * PI / 180.0f;
    constexpr int   FLANK = 6, TIP = 2, ROOT = 2;   // segments per tooth feature

    const float z  = static_cast<float>(s.teeth);
    const float r  = s.pitchRadius();
    const float rb = r * std::cos(PRESSURE_ANGLE);   // base circle: the involute unwinds from it
    const float ra = s.tipRadius();
    const float rf = r - s.dedendum * s.mod;      // root circle
    const float rs = std::max(rb, rf);               // the flank is an involute from here up

    // inv(a) = tan(a) - a. Half the tooth's angular thickness at radius rho
    // follows from its thickness on the pitch circle.
    auto involute = [](float a) { return std::tan(a) - a; };
    const float halfPitch = PI / z;
    const float halfTooth = 0.5f * halfPitch - 0.5f * s.backlash * s.mod / r;
    auto halfAngle = [&](float rho) {
        return halfTooth + involute(PRESSURE_ANGLE) - involute(std::acos(std::min(rb / rho, 1.0f)));
    };
    const float hs     = halfAngle(rs);
    const float ht     = std::max(halfAngle(ra), 0.04f * halfPitch);   // never a knife-edge tip
    const float fillet = 0.3f * (halfPitch - hs);                      // blunt root corner

    Profile p;
    p.reserve(static_cast<std::size_t>(s.teeth) * (2 * FLANK + TIP + 2 * ROOT + 2));
    for (int k = 0; k < s.teeth; ++k) {
        const float c = TWO_PI * static_cast<float>(k) / z;   // tooth centre
        for (int i = 0; i <= ROOT; ++i)  p.push_back(polar(rf, c + mix(-halfPitch, -(hs + fillet), i, ROOT)));
        for (int i = 0; i <= FLANK; ++i) {
            const float rho = mix(rs, ra, i, FLANK);
            p.push_back(polar(rho, c - std::max(halfAngle(rho), ht)));
        }
        for (int i = 1; i < TIP; ++i)    p.push_back(polar(ra, c + mix(-ht, ht, i, TIP)));
        for (int i = FLANK; i >= 0; --i) {
            const float rho = mix(rs, ra, i, FLANK);
            p.push_back(polar(rho, c + std::max(halfAngle(rho), ht)));
        }
        for (int i = 0; i < ROOT; ++i)   p.push_back(polar(rf, c + mix(hs + fillet, halfPitch, i, ROOT)));
    }
    return p;
}

Profile internalGear(int teeth, float mod, float backlash) {
    // The tooth spaces of a ring gear have the shape of the teeth of an
    // external gear with the same tooth count: build that gear (tip and root
    // heights swapped, backlash widening the space) and turn it by half a
    // pitch, so an inward tooth -- a gap of the external outline -- is on +X.
    const GearSpec space{ .teeth = teeth, .mod = mod, .addendum = 1.25f, .dedendum = 1.0f, .backlash = -backlash };
    return rotated(gear(space), PI / static_cast<float>(teeth));
}

Profile circleLike(const Profile& like, float radius) {
    Profile p;
    p.reserve(like.size());
    for (const Vec2& q : like) p.push_back(polar(radius, std::atan2(q.y, q.x)));
    return p;
}

Profile genevaWheel(const GenevaSpec& s) {
    constexpr int ARC = 4, LOCK = 20, END = 10;   // segments: rim arcs, locking arc, slot end

    const float n      = static_cast<float>(s.slots);
    const float a      = s.centerDistance;
    const float R      = s.wheelRadius();
    const float w      = s.pinRadius + 0.02f;                  // slot half-width
    const float rl     = s.lockRadius + s.clearance;           // concave locking arcs
    const float slotX  = a - s.crankRadius() - 0.04f;          // centre of the slot's round end
    const float rimX   = std::sqrt(R * R - w * w);             // slot edge on the rim
    const float sector = TWO_PI / n, half = PI / n;
    const float edge   = std::asin(w / R);
    // Where a locking arc (centred at distance a, half a sector off the slot)
    // meets the rim, seen from the wheel centre and from the arc's centre.
    const float gamma  = std::acos((R * R + a * a - rl * rl) / (2.0f * R * a));
    const float psi    = std::acos((a * a + rl * rl - R * R) / (2.0f * a * rl));

    Profile p;
    for (int k = 0; k < s.slots; ++k) {
        const float alpha = static_cast<float>(k) * sector;   // slot axis
        const float beta  = alpha + half;                     // locking arc axis
        const Vec2  ax = polar(1.0f, alpha), ay{ -ax.y, ax.x };
        auto slot = [&](float x, float y) { return ax * x + ay * y; };

        // Slot: in along one wall, around the end, out along the other.
        p.push_back(slot(rimX, -w));
        for (int i = 0; i <= END; ++i) {
            const float phi = -0.5f * PI - mix(0.0f, PI, i, END);
            p.push_back(slot(slotX + w * std::cos(phi), w * std::sin(phi)));
        }
        p.push_back(slot(rimX, w));

        // Rim, concave locking arc, rim up to the next slot.
        for (int i = 1; i <= ARC; ++i) p.push_back(polar(R, alpha + mix(edge, half - gamma, i, ARC)));
        const Vec2 c = polar(a, beta);
        for (int i = 1; i < LOCK; ++i) p.push_back(c + polar(rl, beta + PI + mix(psi, -psi, i, LOCK)));
        for (int i = 0; i < ARC; ++i)  p.push_back(polar(R, beta + mix(gamma, half - edge, i, ARC)));
    }
    return p;
}

Profile genevaLock(const GenevaSpec& s) {
    constexpr int DISC = 64, RELIEF = 16;

    const float a  = s.centerDistance;
    const float rl = s.lockRadius;
    const float R  = s.wheelRadius() + 2.0f * s.clearance;   // the wheel tips sweep through this circle
    const float gamma = std::acos((rl * rl + a * a - R * R) / (2.0f * rl * a));
    const float psi   = std::acos((a * a + R * R - rl * rl) / (2.0f * a * R));

    Profile p;
    for (int i = 0; i <= DISC; ++i)  p.push_back(polar(rl, mix(gamma, TWO_PI - gamma, i, DISC)));
    for (int i = 1; i < RELIEF; ++i) p.push_back(Vec2{ a, 0.0f } + polar(R, PI + mix(psi, -psi, i, RELIEF)));
    return p;
}

Profile rotated(Profile p, float angle) {
    const float c = std::cos(angle), s = std::sin(angle);
    for (Vec2& q : p) q = { q.x * c - q.y * s, q.x * s + q.y * c };
    return p;
}

} // namespace profile
