#pragma once
#include <cstdint>
#include <span>
#include <vector>

#include "gpu_types.h"
#include "profiles.h"
#include "vec3.h"

// Index of a mesh in the builder's pool (one BLAS each).
using MeshId = uint32_t;

// One mesh: its slice of the shared vertex / index buffers.
struct MeshRange {
    uint32_t firstIndex = 0, indexCount = 0;
    uint32_t firstVert  = 0, vertCount  = 0;
};

// -----------------------------------------------------------------------------
//  Generates every mesh once, in LOCAL space, into one shared vertex / index
//  pool. Colour and material are per instance, so vertices carry only
//  position + normal. Every solid is closed and its normals point outwards:
//  the shaders tell entering glass from leaving it by them.
//
//  Usage: begin(); <shape>(...); [<shape>(...);] MeshId id = end();
//  Machine parts are prisms: a 2D profile (profiles.h) extruded along local Z.
// -----------------------------------------------------------------------------
class MeshBuilder {
public:
    void   begin() noexcept;
    MeshId end();

    void sphere(float radius, int stacks = 24, int slices = 48);

    // A flat rectangle origin + s*u + t*v (s, t in 0..1) facing along `normal`:
    // walls, floors, light panels.
    void rectangle(const Vec3& origin, const Vec3& u, const Vec3& v, const Vec3& normal);

    // Solid of revolution about the local Y axis. `outline` is the closed
    // cross-section in the (radius, y) half-plane, counter-clockwise; edges
    // lying on the axis produce no surface. Glassware, round stands.
    void revolve(const Profile& outline, int segments = 64);

    // `outline` minus `holes`, extruded from z0 to z1. Any simple polygons
    // (counter-clockwise); the caps are triangulated by ear clipping.
    void extrude(const Profile& outline, std::span<const Profile> holes, float z0, float z1);
    void extrude(const Profile& outline, float z0, float z1) { extrude(outline, {}, z0, z1); }

    // Prism between two loops with the same point count whose i-th points pair
    // up (same polar angle): caps become one clean quad strip. Used for gears,
    // whose outlines are too dense for ear clipping to be worth it.
    void extrudeRing(const Profile& inner, const Profile& outer, float z0, float z1);

    [[nodiscard]] const std::vector<Vertex>&    vertices() const noexcept { return verts_; }
    [[nodiscard]] const std::vector<uint32_t>&  indices()  const noexcept { return indices_; }
    [[nodiscard]] const std::vector<MeshRange>& meshes()   const noexcept { return meshes_; }

private:
    uint32_t vertex(const Vec3& p, const Vec3& n);
    void     triangle(uint32_t a, uint32_t b, uint32_t c);
    void     quad(uint32_t a, uint32_t b, uint32_t c, uint32_t d);   // a-b-c, a-c-d

    // Face normal of edge i -> i+1 of a closed loop, pointing away from the
    // material when the loop is counter-clockwise (zero for a degenerate edge).
    [[nodiscard]] static std::vector<Vec2> edgeNormals(const Profile& loop);

    // Side wall of a closed loop. Neighbouring faces closer than the crease
    // angle share a smooth normal (bores, rims, involute flanks); sharper
    // corners stay faceted (tooth tips, slot corners). `sign` = +1 when the
    // material is inside the loop, -1 for a hole.
    void wall(const Profile& loop, float z0, float z1, float sign);

    std::vector<Vertex>    verts_;
    std::vector<uint32_t>  indices_;
    std::vector<MeshRange> meshes_;
    uint32_t startVert_ = 0, startIndex_ = 0;
};
