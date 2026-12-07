#pragma once
#include <cstdint>

#include "vec3.h"

// ---- Window -----------------------------------------------------------------
inline constexpr uint32_t WIDTH     = 1280;   // viewport = render resolution
inline constexpr uint32_t HEIGHT    = 800;
inline constexpr uint32_t TOOLBAR_H = 40;     // button strip above the viewport

// ---- Scene limits -----------------------------------------------------------
inline constexpr uint32_t MAX_INSTANCES = 96;   // the laboratory + the parts of one mechanism

// ---- Camera -----------------------------------------------------------------
inline constexpr Vec3  ORBIT_CENTER{ 0.0f, 2.9f, 0.0f };
inline constexpr float FOV_Y_DEG = 45.0f;
inline constexpr float Z_NEAR    = 0.1f;
inline constexpr float Z_FAR     = 100.0f;

// ---- Key light: the bulb of the bench lamp, a visible emissive sphere --------
// Position, size, tint and emission reach the shaders through the frame UBO.
inline constexpr Vec3  LIGHT_POS{ -3.5f, 8.5f, 4.5f };
inline constexpr float LIGHT_RADIUS   = 1.2f;                  // bigger = softer shadows
inline constexpr Vec3  LIGHT_COLOR{ 1.0f, 0.95f, 0.85f };      // warm tint
inline constexpr float LIGHT_EMISSION = 90.0f;                 // HDR radiance

// ---- Fill light: the ceiling panels -----------------------------------------
inline constexpr float PANEL_EMISSION = 4.0f;                  // HDR radiance

// ---- Animation --------------------------------------------------------------
inline constexpr float DEFAULT_SPEED = 0.9f;    // input shaft, radians per second
inline constexpr float MIN_SPEED     = 0.1f;
inline constexpr float MAX_SPEED     = 8.0f;

// ---- Renderer quality -------------------------------------------------------
inline constexpr uint32_t SAMPLES_PER_FRAME = 24;   // lower on weaker GPUs
inline constexpr uint32_t MAX_PATH_LENGTH   = 12;   // stacked glass parts need a few bounces
static_assert(SAMPLES_PER_FRAME % 3 == 0, "dispersion cycles the hero wavelength over R, G, B per sample");

#ifdef NDEBUG
inline constexpr bool ENABLE_VALIDATION = false;
#else
inline constexpr bool ENABLE_VALIDATION = true;
#endif
