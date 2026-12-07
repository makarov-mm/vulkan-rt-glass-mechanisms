// Everything the Whitted (raygen_rt) and path-traced (raygen_pt) ray-gen
// shaders share: bindings, camera, RNG, sampling helpers, the dispersive
// glass interaction and the per-pixel temporal accumulation. The two
// renderers differ only in how they shade diffuse / reflective surfaces.
#ifndef RAYGEN_COMMON_GLSL
#define RAYGEN_COMMON_GLSL

#include "payload.glsl"
#include "display.glsl"

layout(binding = 0, set = 0) uniform accelerationStructureEXT topLevelAS;
layout(binding = 1, set = 0, rgba8) uniform image2D outImage;
layout(binding = 2, set = 0) uniform FrameUniforms {   // FrameUniforms in src/gpu_types.h
    mat4  viewInverse;
    mat4  projInverse;
    vec4  light;        // xyz = position, w = radius (spherical area light)
    vec4  lightColor;   // rgb = tint, w = emitted radiance (HDR)
    uvec4 frame;        // x = accumulated frame index (0 while anything moves), y = free-running,
                        // z = samples per frame, w = max path length
    vec4  panelRect[2]; // ceiling panels (facing down): (x0, z0, x1, z1) each
    vec4  panel;        // x = height (world y), y = area of one panel, z = panel count
    vec4  panelColor;   // rgb = tint, w = emitted radiance (HDR)
    uvec4 options;      // x = 1: true caustics in the path tracer
} ubo;
layout(binding = 5, set = 0, rgba32f) uniform image2D accumImage;   // rgb = running mean, a = sample count
layout(binding = 6, set = 0, rgba32f) uniform image2D histImage;    // xyz = previous primary hit, w = glass signature

layout(location = 0) rayPayloadEXT HitPayload payload;
layout(location = 1) rayPayloadEXT float      shadowed;

const float PI     = 3.14159265358979;
const float TWO_PI = 6.28318530717959;
const float EPS    = 0.001;

// Instance masks (MASK_* in src/gpu_types.h).
const uint MASK_OPAQUE = 0x01u;
const uint MASK_GLASS  = 0x02u;
const uint MASK_ALL    = 0xFFu;

// Per-channel IOR for chromatic dispersion (exaggerated for visibility).
const float IOR_R = 1.50, IOR_G = 1.52, IOR_B = 1.54;
const float GLASS_R0 = ((1.0 - IOR_G) / (1.0 + IOR_G)) * ((1.0 - IOR_G) / (1.0 + IOR_G));

// ---------------------------------------------------------------------------
//  Random numbers: PCG
// ---------------------------------------------------------------------------
uint pcgHash(uint v) {
    uint state = v * 747796405u + 2891336453u;
    uint word  = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}
uint pcg(inout uint state) {
    state = state * 747796405u + 2891336453u;
    uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}
float rnd(inout uint state) { return float(pcg(state)) * (1.0 / 4294967296.0); }

// Decorrelated seed per pixel and global sample index. Chained hashing avoids
// the diagonal patterns a linear combination of the inputs can produce.
uint pixelSeed(uint sampleIndex) {
    return pcgHash(gl_LaunchIDEXT.x + pcgHash(gl_LaunchIDEXT.y + pcgHash(sampleIndex)));
}

// ---------------------------------------------------------------------------
//  Camera
// ---------------------------------------------------------------------------
vec3 cameraOrigin() { return (ubo.viewInverse * vec4(0, 0, 0, 1)).xyz; }

// Primary ray direction through `pixel` (in launch pixels, centre = +0.5).
vec3 cameraDir(vec2 pixel) {
    vec2 d      = pixel / vec2(gl_LaunchSizeEXT.xy) * 2.0 - 1.0;
    vec4 target = ubo.projInverse * vec4(d.x, d.y, 1, 1);
    return normalize((ubo.viewInverse * vec4(normalize(target.xyz), 0)).xyz);
}

// Angular size of one pixel (radians), for the pattern filter footprint.
// abs() because the projection bakes in the Vulkan Y flip.
float pixelSpread() {
    return 2.0 * abs(ubo.projInverse[1][1]) / float(gl_LaunchSizeEXT.y);
}

// ---------------------------------------------------------------------------
//  Scene helpers
// ---------------------------------------------------------------------------
// The laboratory is a closed room, so no ray should ever miss. This is what a
// path is given when it runs out of bounces inside a chain of glass (and the
// answer to a miss, should the camera leave the room): the room's mean
// radiance, about what such a path would have gathered.
const vec3 ROOM_GLOW = vec3(0.42, 0.43, 0.44);

// ---- Procedural surface patterns -------------------------------------------
// Every pattern is band-limited by hand: `w` is the filter width in pattern
// cells (how much of the pattern one pixel covers). At w -> 0 the pattern is
// sharp; as w grows its edges soften, and beyond half a cell it fades into
// its mean value. Without this, grout lines and holes turn into moire in the
// distance and in reflections.

// Share of grout at uv (in tiles): lines of half-width `halfWidth` on the cell borders.
float groutCoverage(vec2 uv, float halfWidth, float w) {
    float f    = max(w, 1e-4);
    vec2  d    = abs(fract(uv - 0.5) - 0.5);                           // distance to the nearest line, per axis
    vec2  line = 1.0 - smoothstep(halfWidth - f, halfWidth + f, d);
    float mean = 4.0 * halfWidth;                                      // two lines per cell, each 2 * halfWidth wide
    return mix(max(line.x, line.y), mean, smoothstep(0.25, 0.75, w));
}

// Share of hole at uv (in grid cells): a round hole of radius r at every cell centre.
float holeCoverage(vec2 uv, float r, float w) {
    float f = max(w, 1e-4);
    float d = length(fract(uv) - 0.5);
    return mix(1.0 - smoothstep(r - f, r + f, d), PI * r * r, smoothstep(0.25, 0.75, w));
}

// A little tone variation from tile to tile (fired ceramic is never uniform).
float tileTone(vec2 cell) {
    return 1.0 + 0.05 * (fract(sin(dot(cell, vec2(127.1, 311.7))) * 43758.5453) - 0.5);
}

vec3 tiled(vec3 color, vec2 uv, float w) {
    const vec3 GROUT = vec3(0.50, 0.50, 0.48);
    float tone = mix(tileTone(floor(uv)), 1.0, smoothstep(0.25, 0.75, w));
    return mix(color * tone, color * GROUT, groutCoverage(uv, 0.012, w));
}

// Albedo at the current payload hit. The footprint grows with the path
// length and stretches at grazing angles (clamped so it cannot explode).
vec3 surfaceAlbedo(vec3 N, vec3 dir, float pathLen) {
    int pattern = int(payload.pattern + 0.5);
    if (pattern == PATTERN_NONE) return payload.albedo;

    const float WAINSCOT   = 12.0;                       // wall tiles end here (world y)
    const vec3  WALL_PAINT = vec3(0.90, 0.89, 0.84);

    vec3  p     = payload.hitPos;
    float scale = payload.patternScale;
    float w     = pathLen * pixelSpread() / max(abs(dot(N, dir)), 0.25) / scale;

    if (pattern == PATTERN_HOLES) {
        if (N.y < 0.5) return payload.albedo;            // only the top face is drilled
        return mix(payload.albedo, vec3(0.03), holeCoverage(p.xz / scale, 0.13, w));
    }

    // Tiles lie in the plane of the surface: pick the two axes across the normal.
    vec3 a  = abs(N);
    vec2 uv = ((a.y > a.x && a.y > a.z) ? p.xz : (a.x > a.z) ? p.zy : p.xy) / scale;
    if (pattern == PATTERN_WALL) {
        // Tiles below the wainscot, paint above; the edge is filtered like the rest.
        float painted = smoothstep(-w, w, (p.y - WAINSCOT) / scale);
        return mix(tiled(payload.albedo, uv, w), WALL_PAINT, painted);
    }
    return tiled(payload.albedo, uv, w);
}

void basis(vec3 n, out vec3 t, out vec3 b) {
    vec3 a = abs(n.x) > 0.9 ? vec3(0, 1, 0) : vec3(1, 0, 0);
    t = normalize(cross(n, a));
    b = cross(n, t);
}

// Uniform direction inside the cone of half-angle acos(cosThetaMax) around dir.
// pdf (solid angle) = 1 / (2*PI*(1 - cosThetaMax)).
vec3 sampleCone(vec3 dir, float cosThetaMax, float u1, float u2) {
    float cosT = mix(1.0, cosThetaMax, u1);
    float sinT = sqrt(max(0.0, 1.0 - cosT * cosT));
    float phi  = TWO_PI * u2;
    vec3 t, b; basis(dir, t, b);
    return normalize(t * (cos(phi) * sinT) + b * (sin(phi) * sinT) + dir * cosT);
}

// 1 if an instance matching `mask` blocks the segment, 0 if it reaches tmax.
float traceShadow(vec3 origin, vec3 L, float tmax, uint mask) {
    shadowed = 1.0;
    traceRayEXT(topLevelAS,
        gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsOpaqueEXT | gl_RayFlagsSkipClosestHitShaderEXT,
        mask, 0, 0, 1, origin, EPS, L, tmax, 1);
    return shadowed;
}

// Closest hit among the instances matching `mask`, no further than tmax,
// into `payload`; payload.t < 0 on a miss.
void traceClosest(vec3 origin, vec3 dir, float tmax, uint mask) {
    payload.t = 0.0;
    traceRayEXT(topLevelAS, gl_RayFlagsOpaqueEXT, mask, 0, 0, 0, origin, EPS, dir, tmax, 0);
}
void traceClosest(vec3 origin, vec3 dir) { traceClosest(origin, dir, 10000.0, MASK_ALL); }

// Fresnel reflectance of glass (Schlick) for a ray `dir` meeting normal N.
float glassFresnel(vec3 N, vec3 dir) {
    float cosI = clamp(dot(-dir, N), 0.0, 1.0);
    return GLASS_R0 + (1.0 - GLASS_R0) * pow(1.0 - cosI, 5.0);
}

// Tint a ray picks up each time it crosses a glass surface (coloured glass).
vec3 glassTint(vec3 albedo) { return mix(vec3(1.0), albedo, 0.65); }

// How much of a light's radiance reaches P along L over the distance tmax.
// Opaque parts block it. Glass does not: following the light through glass
// properly means finding caustic paths, which no shadow ray can do, so the
// classic stand-in is a transmissive shadow -- the nearest glass part tints
// the light as if it went straight through one pane (two surface crossings).
// Clobbers `payload`.
const float PANE_LOSS = 0.80;   // Fresnel loss and the light refracted away

vec3 lightVisibility(vec3 P, vec3 L, float tmax) {
    traceClosest(P, L, tmax, MASK_ALL);
    if (payload.t < 0.0) return vec3(1.0);                      // the usual case: one ray
    if (int(payload.matId + 0.5) != MAT_GLASS) return vec3(0.0);
    vec3 tint = glassTint(payload.albedo);
    return tint * tint * PANE_LOSS * (1.0 - traceShadow(P, L, tmax, MASK_OPAQUE));
}

float maxComponent(vec3 v) { return max(v.r, max(v.g, v.b)); }

// ---------------------------------------------------------------------------
//  Dispersive Fresnel glass (hero wavelength). Reflects or refracts the ray at
//  the current payload hit. With `split` the choice is stochastic, decided by
//  `u` against the Fresnel reflectance; without it the ray always refracts
//  (reflecting only on total internal reflection) and the reflected share is
//  dropped from the throughput -- deterministic, so free of noise. On the
//  first refraction the path collapses to its hero channel (x3 keeps the
//  energy), so over a frame each channel sees its own IOR -> dispersion, no
//  channel noise.
// ---------------------------------------------------------------------------
void glassScatter(vec3 N, int hero, bool split, float u,
                  inout vec3 origin, inout vec3 dir, inout vec3 throughput, inout bool dispersed) {
    float ior  = (hero == 0) ? IOR_R : (hero == 1) ? IOR_G : IOR_B;
    float eta  = (payload.frontFace > 0.5) ? (1.0 / ior) : ior;
    float fres = glassFresnel(N, dir);

    vec3 refr = refract(dir, N, eta);
    bool tir  = dot(refr, refr) < 1e-6;

    if (tir || (split && u < fres)) {
        dir    = reflect(dir, N);
        origin = payload.hitPos + N * EPS;          // reflection stays full-colour
    } else {
        dir    = normalize(refr);
        origin = payload.hitPos - N * EPS;
        if (!dispersed) {
            vec3 mask = (hero == 0) ? vec3(1, 0, 0) : (hero == 1) ? vec3(0, 1, 0) : vec3(0, 0, 1);
            throughput *= 3.0 * mask;
            dispersed = true;
        }
        throughput *= glassTint(payload.albedo);
        if (!split) throughput *= 1.0 - fres;
    }
    throughput *= vec3(0.98);                                 // very light absorption
}

// ---------------------------------------------------------------------------
//  Per-pixel adaptive temporal accumulation
//
//  While the mechanism runs or the camera moves the host restarts the
//  accumulation every frame (frame.x == 0). Once everything rests, pixels
//  accumulate forever and converge to a clean, sharp image. The per-pixel
//  test is a second line of defence: a pixel whose primary hit moved -- or,
//  for glass, whose refraction-chain signature changed -- resets on its own.
//  Returns the accumulated HDR colour.
// ---------------------------------------------------------------------------
vec3 accumulate(ivec2 pix, vec3 color, vec3 curPos, float curSig) {
    vec4  prevHist = imageLoad(histImage, pix);
    float camDist  = distance(curPos, cameraOrigin());
    float moved    = distance(curPos, prevHist.xyz);
    bool  reset    = (ubo.frame.x == 0u)
                  || (moved > 0.0008 * camDist + 0.0012)
                  || (abs(curSig - prevHist.w) > 0.02);

    vec4  prevAcc = imageLoad(accumImage, pix);
    float count   = reset ? 0.0 : prevAcc.a;
    vec3  accum   = (count < 0.5) ? color : mix(prevAcc.rgb, color, 1.0 / (count + 1.0));
    imageStore(accumImage, pix, vec4(accum, count + 1.0));
    imageStore(histImage,  pix, vec4(curPos, curSig));
    return accum;
}

// Non-jittered centre ray of this pixel -> world hit position (the sky gives
// a stable far point). Used by the motion test only, so no AA jitter here.
// Leaves the hit in `payload`.
vec3 primaryHitPos() {
    vec3 origin = cameraOrigin();
    vec3 dir    = cameraDir(vec2(gl_LaunchIDEXT.xy) + 0.5);
    traceClosest(origin, dir);
    return (payload.t < 0.0) ? origin + dir * 1000.0 : payload.hitPos;
}

// One full (jittered) sample of the pixel; defined by each ray-gen shader.
vec3 renderSample(inout uint seed, int sampleIdx, int spp);

// Mean of this frame's samples. The seed follows the free-running frame
// counter (frame.y), not the accumulation counter, so the noise keeps
// changing while the camera moves.
vec3 renderPixel() {
    int  spp   = max(1, int(ubo.frame.z));
    vec3 color = vec3(0.0);
    for (int s = 0; s < spp; ++s) {
        uint seed = pixelSeed(ubo.frame.y * uint(spp) + uint(s));
        color += renderSample(seed, s, spp);
    }
    return color / float(spp);
}

#endif
