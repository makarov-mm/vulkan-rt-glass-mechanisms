#version 460
#extension GL_EXT_ray_tracing : require
#extension GL_GOOGLE_include_directive : require

#include "payload.glsl"

layout(location = 0) rayPayloadInEXT HitPayload payload;
hitAttributeEXT vec2 attribs;   // barycentrics of the hit

// Prototype vertex: position + normal in LOCAL space (Vertex in src/gpu_types.h).
struct Vertex {
    vec4 pos;      // xyz = position
    vec4 normal;   // xyz = normal
};

// Per-instance shading data (GpuObj in src/gpu_types.h), indexed by gl_InstanceCustomIndexEXT.
//   color  : rgb = albedo / glass tint
//   params : x = material id (MAT_*), y = reflectivity (panels: radiance),
//            z = pattern id (PATTERN_*), w = pattern grid pitch
//   mesh   : x = first index of this instance's mesh in the shared index buffer
struct ObjData {
    vec4  color;
    vec4  params;
    uvec4 mesh;
};

layout(std430, set = 0, binding = 3) readonly buffer Vertices { Vertex  v[]; } vertices;
layout(std430, set = 0, binding = 4) readonly buffer Indices  { uint    i[]; } indices;
layout(std430, set = 0, binding = 7) readonly buffer Objects  { ObjData o[]; } objects;

void main() {
    ObjData od = objects.o[gl_InstanceCustomIndexEXT];

    // gl_PrimitiveID is relative to this instance's BLAS, whose index slice
    // starts at od.mesh.x; the stored indices address the shared vertex buffer.
    uint   fi = od.mesh.x + 3u * uint(gl_PrimitiveID);
    Vertex v0 = vertices.v[indices.i[fi + 0u]];
    Vertex v1 = vertices.v[indices.i[fi + 1u]];
    Vertex v2 = vertices.v[indices.i[fi + 2u]];

    // Object -> world: instances are rigid (rotation + translation), so
    // normals transform like directions.
    mat3 toWorld = mat3(gl_ObjectToWorldEXT);
    vec3 bary    = vec3(1.0 - attribs.x - attribs.y, attribs.x, attribs.y);
    vec3 Ns      = normalize(toWorld * (v0.normal.xyz * bary.x + v1.normal.xyz * bary.y + v2.normal.xyz * bary.z));

    // Which side was hit is decided by the true (geometric) normal: a smooth
    // shading normal leans near silhouettes and would call a grazing exit an
    // entry, which corrupts the refraction chain. The vertex normals point
    // out of the solid, so they orient the face normal whatever the winding.
    vec3 Ng = normalize(toWorld * cross(v1.pos.xyz - v0.pos.xyz, v2.pos.xyz - v0.pos.xyz));
    if (dot(Ng, Ns) < 0.0) Ng = -Ng;
    bool front = dot(Ng, gl_WorldRayDirectionEXT) < 0.0;

    // Shade with the smooth normal, facing the ray; where it leans past the
    // ray, fall back to the face normal.
    vec3 N = front ? Ns : -Ns;
    if (dot(N, gl_WorldRayDirectionEXT) > -1e-3) N = front ? Ng : -Ng;

    payload.hitPos       = gl_WorldRayOriginEXT + gl_WorldRayDirectionEXT * gl_HitTEXT;
    payload.normal       = N;
    payload.albedo       = od.color.rgb;
    payload.reflectivity = od.params.y;
    payload.matId        = od.params.x;
    payload.t            = gl_HitTEXT;
    payload.frontFace    = front ? 1.0 : 0.0;
    payload.pattern      = od.params.z;
    payload.patternScale = od.params.w;
}
