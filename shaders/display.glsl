// Display transform, shared by both ray-gen shaders and the denoiser so the
// two renderers (and denoised vs raw) stay tonally identical.
#ifndef DISPLAY_GLSL
#define DISPLAY_GLSL

// ACES filmic tone map (Narkowicz fit).
vec3 acesToneMap(vec3 x) {
    const float a = 2.51, b = 0.03, c = 2.43, d = 0.59, e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

// HDR radiance -> display value: ACES, then gamma 2.2.
vec3 toDisplay(vec3 hdr) {
    return pow(acesToneMap(hdr), vec3(1.0 / 2.2));
}

#endif
