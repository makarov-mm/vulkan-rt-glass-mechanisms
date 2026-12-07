#include "mesh_builder.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <limits>
#include <numbers>
#include <utility>

namespace {
constexpr float PI     = std::numbers::pi_v<float>;
constexpr float TWO_PI = 2.0f * PI;

// Faces meeting at less than this angle are shaded as one smooth surface.
constexpr float CREASE_COS = 0.8f;   // ~37 degrees

// ---- 2D polygon triangulation (ear clipping, holes joined by bridges) -------
// Runs once per mesh at startup on a few hundred points, in double precision.
struct P2 {
    double x = 0.0, y = 0.0;
};
double cross(P2 o, P2 a, P2 b) noexcept { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); }
bool   same(P2 a, P2 b) noexcept { return std::abs(a.x - b.x) < 1e-9 && std::abs(a.y - b.y) < 1e-9; }

double signedArea(const Profile& p) noexcept {
    double a = 0.0;
    for (std::size_t i = 0, n = p.size(); i < n; ++i) {
        const Vec2 &u = p[i], &v = p[(i + 1) % n];
        a += static_cast<double>(u.x) * v.y - static_cast<double>(v.x) * u.y;
    }
    return 0.5 * a;
}

// True when the open segments ab and cd cross (touching ends do not count).
bool segmentsCross(P2 a, P2 b, P2 c, P2 d) noexcept {
    constexpr double EPS = 1e-12;
    const double d1 = cross(a, b, c), d2 = cross(a, b, d), d3 = cross(c, d, a), d4 = cross(c, d, b);
    return ((d1 > EPS && d2 < -EPS) || (d1 < -EPS && d2 > EPS)) &&
           ((d3 > EPS && d4 < -EPS) || (d3 < -EPS && d4 > EPS));
}

bool insideTriangle(P2 p, P2 a, P2 b, P2 c) noexcept {
    constexpr double EPS = -1e-12;   // points on the border count as inside
    return cross(a, b, p) >= EPS && cross(b, c, p) >= EPS && cross(c, a, p) >= EPS;
}

struct Triangulation {
    std::vector<P2>       points;      // outline first, then each hole
    std::vector<uint32_t> triangles;   // counter-clockwise
};

Triangulation triangulate(const Profile& outline, std::span<const Profile> holes) {
    Triangulation t;
    std::vector<uint32_t> poly;   // the polygon still to be clipped, counter-clockwise

    auto append = [&](const Profile& loop, bool reversed) {
        std::vector<uint32_t> ids;
        for (std::size_t i = 0; i < loop.size(); ++i) {
            const Vec2& v = loop[reversed ? loop.size() - 1 - i : i];
            ids.push_back(static_cast<uint32_t>(t.points.size()));
            t.points.push_back({ v.x, v.y });
        }
        return ids;
    };
    poly = append(outline, signedArea(outline) < 0.0);

    // Holes run clockwise, so the material stays on the left of every edge.
    std::vector<std::vector<uint32_t>> holeLoops;
    for (const Profile& h : holes) holeLoops.push_back(append(h, signedArea(h) > 0.0));

    auto blocked = [&](P2 a, P2 b, std::size_t firstHole) {
        for (std::size_t i = 0, n = poly.size(); i < n; ++i)
            if (segmentsCross(a, b, t.points[poly[i]], t.points[poly[(i + 1) % n]])) return true;
        for (std::size_t h = firstHole; h < holeLoops.size(); ++h)
            for (std::size_t i = 0, n = holeLoops[h].size(); i < n; ++i)
                if (segmentsCross(a, b, t.points[holeLoops[h][i]], t.points[holeLoops[h][(i + 1) % n]])) return true;
        return false;
    };

    // Join every hole to the polygon by the shortest unobstructed bridge: the
    // bridge is walked in and back out, which turns polygon + hole into one
    // (weakly) simple polygon.
    for (std::size_t h = 0; h < holeLoops.size(); ++h) {
        const std::vector<uint32_t>& hole = holeLoops[h];
        double      best  = std::numeric_limits<double>::max();
        std::size_t bestP = 0, bestH = 0;
        for (std::size_t i = 0; i < poly.size(); ++i) {
            for (std::size_t j = 0; j < hole.size(); ++j) {
                const P2 a = t.points[poly[i]], b = t.points[hole[j]];
                const double d = (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y);
                if (d < best && !blocked(a, b, h)) { best = d; bestP = i; bestH = j; }
            }
        }
        assert(best < std::numeric_limits<double>::max() && "hole cannot be reached from the outline");

        std::vector<uint32_t> joined(poly.begin(), poly.begin() + static_cast<std::ptrdiff_t>(bestP) + 1);
        for (std::size_t j = 0; j <= hole.size(); ++j) joined.push_back(hole[(bestH + j) % hole.size()]);
        joined.insert(joined.end(), poly.begin() + static_cast<std::ptrdiff_t>(bestP), poly.end());
        poly = std::move(joined);
    }

    // Ear clipping: cut off convex corners that contain no other vertex.
    std::size_t i = 0, rejected = 0;
    while (poly.size() > 3) {
        const std::size_t n  = poly.size();
        const uint32_t    ia = poly[(i + n - 1) % n], ib = poly[i % n], ic = poly[(i + 1) % n];
        const P2 a = t.points[ia], b = t.points[ib], c = t.points[ic];
        const double turn = cross(a, b, c);

        bool ear = turn > 1e-12;
        for (std::size_t j = 0; ear && j < n; ++j) {
            const P2 q = t.points[poly[j]];
            if (same(q, a) || same(q, b) || same(q, c)) continue;   // also the far end of a bridge
            if (insideTriangle(q, a, b, c)) ear = false;
        }
        // Numerical dead end (nothing clipped in a whole round): drop a corner
        // anyway. Collinear corners are dropped without a triangle.
        const bool flat   = std::abs(turn) <= 1e-12;
        const bool forced = rejected >= n;
        if (ear || flat || forced) {
            if (ear || (forced && turn > 0.0)) t.triangles.insert(t.triangles.end(), { ia, ib, ic });
            poly.erase(poly.begin() + static_cast<std::ptrdiff_t>(i % n));
            rejected = 0;
            if (i > 0) --i;   // the previous corner may have become an ear
        } else {
            ++rejected;
            i = (i + 1) % n;
        }
        if (i >= poly.size()) i = 0;
    }
    t.triangles.insert(t.triangles.end(), { poly[0], poly[1], poly[2] });
    return t;
}
} // namespace

// ---- bookkeeping ------------------------------------------------------------

void MeshBuilder::begin() noexcept {
    startVert_  = static_cast<uint32_t>(verts_.size());
    startIndex_ = static_cast<uint32_t>(indices_.size());
}

MeshId MeshBuilder::end() {
    meshes_.push_back({
        .firstIndex = startIndex_,
        .indexCount = static_cast<uint32_t>(indices_.size()) - startIndex_,
        .firstVert  = startVert_,
        .vertCount  = static_cast<uint32_t>(verts_.size()) - startVert_,
    });
    return static_cast<MeshId>(meshes_.size() - 1);
}

uint32_t MeshBuilder::vertex(const Vec3& p, const Vec3& n) {
    verts_.push_back({ .pos = { p.x, p.y, p.z, 0.0f }, .nrm = { n.x, n.y, n.z, 0.0f } });
    return static_cast<uint32_t>(verts_.size() - 1);
}

void MeshBuilder::triangle(uint32_t a, uint32_t b, uint32_t c) {
    indices_.insert(indices_.end(), { a, b, c });
}

void MeshBuilder::quad(uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    indices_.insert(indices_.end(), { a, b, c, a, c, d });
}

// ---- shapes -----------------------------------------------------------------

void MeshBuilder::sphere(float radius, int stacks, int slices) {
    const auto base = static_cast<uint32_t>(verts_.size());
    for (int i = 0; i <= stacks; ++i) {
        const float phi = PI * static_cast<float>(i) / static_cast<float>(stacks);
        for (int j = 0; j <= slices; ++j) {
            const float theta = TWO_PI * static_cast<float>(j) / static_cast<float>(slices);
            const Vec3 n{ std::sin(phi) * std::cos(theta), std::cos(phi), std::sin(phi) * std::sin(theta) };
            vertex(n * radius, n);
        }
    }
    const auto ring = static_cast<uint32_t>(slices + 1);
    for (uint32_t i = 0; i < static_cast<uint32_t>(stacks); ++i) {
        for (uint32_t j = 0; j < static_cast<uint32_t>(slices); ++j) {
            const uint32_t a = base + i * ring + j;
            const uint32_t b = a + ring;
            triangle(a, b, a + 1);
            triangle(a + 1, b, b + 1);
        }
    }
}

void MeshBuilder::rectangle(const Vec3& origin, const Vec3& u, const Vec3& v, const Vec3& normal) {
    const uint32_t i = vertex(origin, normal);
    vertex(origin + u, normal);
    vertex(origin + u + v, normal);
    vertex(origin + v, normal);
    quad(i, i + 1, i + 2, i + 3);
}

std::vector<Vec2> MeshBuilder::edgeNormals(const Profile& loop) {
    const std::size_t n = loop.size();
    std::vector<Vec2> normals(n);
    for (std::size_t i = 0; i < n; ++i) {
        const Vec2  e   = loop[(i + 1) % n] - loop[i];
        const float len = std::sqrt(e.x * e.x + e.y * e.y);
        if (len > 1e-7f) normals[i] = { e.y / len, -e.x / len };
    }
    return normals;
}

namespace {
bool degenerate(Vec2 n) noexcept { return n.x * n.x + n.y * n.y < 0.5f; }

// Normal of face `own` at a corner it shares with face `neighbour`: blended
// when the two meet below the crease angle, its own otherwise.
Vec2 cornerNormal(Vec2 own, Vec2 neighbour) noexcept {
    if (degenerate(neighbour) || own.x * neighbour.x + own.y * neighbour.y <= CREASE_COS) return own;
    const Vec2  sum = own + neighbour;
    const float len = std::sqrt(sum.x * sum.x + sum.y * sum.y);
    return sum * (1.0f / len);
}
} // namespace

void MeshBuilder::wall(const Profile& loop, float z0, float z1, float sign) {
    const std::size_t       n     = loop.size();
    const std::vector<Vec2> faces = edgeNormals(loop);

    for (std::size_t i = 0; i < n; ++i) {
        if (degenerate(faces[i])) continue;
        const Vec2 a  = loop[i], b = loop[(i + 1) % n];
        const Vec2 na = cornerNormal(faces[i], faces[(i + n - 1) % n]) * sign;
        const Vec2 nb = cornerNormal(faces[i], faces[(i + 1) % n]) * sign;
        const uint32_t v = vertex({ a.x, a.y, z0 }, { na.x, na.y, 0.0f });
        vertex({ b.x, b.y, z0 }, { nb.x, nb.y, 0.0f });
        vertex({ b.x, b.y, z1 }, { nb.x, nb.y, 0.0f });
        vertex({ a.x, a.y, z1 }, { na.x, na.y, 0.0f });
        quad(v, v + 1, v + 2, v + 3);
    }
}

void MeshBuilder::revolve(const Profile& outline, int segments) {
    const std::size_t       n     = outline.size();
    const std::vector<Vec2> faces = edgeNormals(outline);

    // One strip of quads per outline edge; (radius, y) and its 2D normal are
    // swept around the axis.
    for (std::size_t i = 0; i < n; ++i) {
        const Vec2 a = outline[i], b = outline[(i + 1) % n];
        if (degenerate(faces[i]) || (a.x < 1e-6f && b.x < 1e-6f)) continue;   // on the axis: no surface
        const Vec2 na = cornerNormal(faces[i], faces[(i + n - 1) % n]);
        const Vec2 nb = cornerNormal(faces[i], faces[(i + 1) % n]);

        const auto base = static_cast<uint32_t>(verts_.size());
        for (int j = 0; j <= segments; ++j) {
            const float phi = TWO_PI * static_cast<float>(j) / static_cast<float>(segments);
            const float c = std::cos(phi), s = std::sin(phi);
            vertex({ a.x * c, a.y, a.x * s }, { na.x * c, na.y, na.x * s });
            vertex({ b.x * c, b.y, b.x * s }, { nb.x * c, nb.y, nb.x * s });
        }
        for (uint32_t j = 0; j < static_cast<uint32_t>(segments); ++j) {
            const uint32_t v = base + 2 * j;
            quad(v, v + 1, v + 3, v + 2);
        }
    }
}

void MeshBuilder::extrude(const Profile& outline, std::span<const Profile> holes, float z0, float z1) {
    const Triangulation t = triangulate(outline, holes);

    // Caps: the same triangulation at both ends, flat normals along +-Z.
    for (const auto& [z, nz] : { std::pair{ z0, -1.0f }, std::pair{ z1, 1.0f } }) {
        const auto base = static_cast<uint32_t>(verts_.size());
        for (const P2& p : t.points) vertex({ static_cast<float>(p.x), static_cast<float>(p.y), z }, { 0.0f, 0.0f, nz });
        for (std::size_t i = 0; i < t.triangles.size(); i += 3)
            triangle(base + t.triangles[i], base + t.triangles[i + 1], base + t.triangles[i + 2]);
    }

    wall(outline, z0, z1, signedArea(outline) >= 0.0 ? 1.0f : -1.0f);
    for (const Profile& h : holes) wall(h, z0, z1, signedArea(h) >= 0.0 ? -1.0f : 1.0f);
}

void MeshBuilder::extrudeRing(const Profile& inner, const Profile& outer, float z0, float z1) {
    assert(inner.size() == outer.size() && "the loops must pair up point by point");
    const std::size_t n = outer.size();

    for (const auto& [z, nz] : { std::pair{ z0, -1.0f }, std::pair{ z1, 1.0f } }) {
        const auto base = static_cast<uint32_t>(verts_.size());
        for (std::size_t i = 0; i < n; ++i) {
            vertex({ inner[i].x, inner[i].y, z }, { 0.0f, 0.0f, nz });
            vertex({ outer[i].x, outer[i].y, z }, { 0.0f, 0.0f, nz });
        }
        for (std::size_t i = 0; i < n; ++i) {
            const auto a = base + static_cast<uint32_t>(2 * i);
            const auto b = base + static_cast<uint32_t>(2 * ((i + 1) % n));
            quad(a, a + 1, b + 1, b);
        }
    }

    wall(outer, z0, z1, 1.0f);
    wall(inner, z0, z1, -1.0f);
}
