# Vulkan Ray Traced Glass Mechanisms

[![license MIT](https://img.shields.io/badge/license-MIT-blue)](LICENSE)
![C++](https://img.shields.io/badge/C%2B%2B-00599C?logo=cplusplus&logoColor=white)
![Vulkan](https://img.shields.io/badge/Vulkan-AC162C?logo=vulkan&logoColor=white)
![Windows](https://img.shields.io/badge/Windows-0078D6)

[![GitHub Sponsors](https://img.shields.io/github/sponsors/makarov-mm?style=flat&logo=github)](https://github.com/sponsors/makarov-mm)
[![LinkedIn](https://img.shields.io/badge/LinkedIn-0A66C2?logo=linkedin&logoColor=white)](https://www.linkedin.com/in/makarov-mm/)
[![Threads](https://img.shields.io/badge/Threads-000000?logo=threads&logoColor=white)](https://www.threads.net/@m.m.makarov)
[![Instagram](https://img.shields.io/badge/Instagram-E4405F?logo=instagram&logoColor=white)](https://www.instagram.com/m.m.makarov/)

Working mechanisms made of coloured glass, animated in real time and rendered
with hardware ray tracing (`VK_KHR_ray_tracing_pipeline`): a planetary
gearset, a spur gear train, a slider-crank and a Geneva drive, standing on an
optical breadboard in a laboratory. Every gear is a true involute profile,
every pose is exact kinematics, and every pixel is traced: dispersive Fresnel
glass, glass seen through glass, soft coloured shadows and, once the mechanism
rests, path-traced global illumination.

Two renderers share the scene, and the application picks the one that suits
the moment:

- **While the mechanism runs: Whitted ray tracing.** Every frame is complete
  on its own, nothing has to converge, so moving parts stay clean.
- **Once it is paused: Monte Carlo path tracing** with an SVGF-style denoiser.
  The image converges over a few seconds, and what ray tracing cannot compute
  appears: the soft light of the ceiling panels, indirect light, colour
  bleeding - and, as an option, true caustics through the gear teeth.

Zero external dependencies beyond the Vulkan SDK itself: the window and the
toolbar are raw Win32 and all math is inline (no GLFW, no ImGui, no GLM).

## Screenshot
![Screenshot](screenshot.png)

## Mechanisms

| Mechanism | What it shows |
|-----------|---------------|
| **Planetary gearset** | Sun (24 teeth), three planets (18) on a carrier, internal ring gear (60). Hold any of the three coaxial members: ring held gives a 3.5 : 1 reduction, carrier held a 2.5 : 1 reversal, sun held a 1 : 1.4 overdrive - three ratios out of one set of gears |
| **Gear train** | Four spur gears, 14-30-18-24 teeth. The idlers in the middle only flip the direction: the overall ratio is set by the first and the last gear alone |
| **Slider-crank** | Flywheel, connecting rod and a piston in a glass cylinder: rotation into reciprocation |
| **Geneva drive** | Continuous rotation in, one 60 degree step per turn out; between steps the locking disc holds the wheel |

## Controls

| Input | Action |
|-------|--------|
| Toolbar, **1** - **4** | Put a mechanism on stage |
| **Space** | Pause / run. Pausing switches to the path tracer (renderer: auto) |
| **R** | Reverse the direction |
| **Up** / **Down**, **+** / **-** | Faster / slower |
| **M** | Next variant (planetary gearset: which member is held) |
| **T** | Renderer: auto, ray tracing, path tracing |
| **D** | Denoiser on / off (path tracer) |
| **C** | True caustics on / off (path tracer) |
| Mouse drag | Orbit the camera |
| Mouse wheel | Zoom |
| Esc | Quit |

The title bar shows the mechanism, its ratio, the active renderer and the
frame rate.

## The laboratory

The mechanisms are shown in a room rather than on an abstract plane
(`src/environment.*`), all of it procedural - no textures, no model files:

- a tiled room with a wainscot, a tiled floor and two ceiling light panels;
- a bench with an optical breadboard (threaded holes on the 25 mm grid; one
  world unit is about 5 cm), on which the mechanisms stand;
- a bench lamp on a stand: its bulb is the key light of both renderers;
- glassware with coloured liquids - a beaker, an Erlenmeyer flask and a
  measuring cylinder - as solids of revolution;
- a counter with wall cabinets and instruments along the back wall.

Tiles, grout and breadboard holes are evaluated in the ray-gen shaders from
the hit position and band-limited by hand: the pattern softens with the
pixel's footprint and fades into its mean value in the distance and in
reflections, so there is no moire.

## Geometry

Machine parts are prisms: a 2D outline extruded along the shaft axis
(`src/profiles.*`, `src/mesh_builder.*`).

- **Involute gears.** Tooth flanks are sampled from the involute of the base
  circle (20 degree pressure angle), with tip, root and backlash derived from
  the module. The internal ring gear reuses the same construction: its tooth
  *spaces* have the shape of an external gear's teeth.
- **Arbitrary outlines with holes.** The Geneva wheel, the locking disc, the
  connecting rod and the flywheel are triangulated by ear clipping; holes are
  joined to the outline by bridges first.
- **Shading normals follow a crease angle.** Bores, rims and involute flanks
  are smooth; tooth tips and slot corners stay faceted.
- **Glass parts never touch.** A small air gap between neighbouring parts
  (and backlash between meshing teeth) keeps "entering glass" and "leaving
  glass" unambiguous for every ray. Steel pins and shafts may pass through
  anything.

## Kinematics

Each mechanism (`src/mechanisms.cpp`) keeps a few shaft angles in double
precision, and every pose is a closed-form function of them, so parts cannot
drift apart however long the animation runs.

- **Meshing phase.** For a pair of gears the driven angle follows from the
  driver's by one formula that also places a tooth of one in a gap of the
  other on the line of centres.
- **Planetary gearset.** Sun and ring angles are the state; the carrier
  follows from the Willis equation `sun * Zs + ring * Zr = carrier * (Zs + Zr)`.
  Holding a member only changes which angles the input advances, so switching
  variants never makes the gears jump.
- **Slider-crank.** The wrist pin stays on the cylinder axis, one rod length
  from the crank pin.
- **Geneva drive.** While the pin is inside a slot the slot points at it;
  outside, the wheel rests half a step either side of the line of centres.

## Rendering features

- **Animation through instancing** - one BLAS per mesh, built once with
  `PREFER_FAST_TRACE` (the three planets share one). Every part is a TLAS
  instance carrying its own rigid 3x4 transform, so animating a mechanism only
  rewrites the instance buffer and rebuilds the TLAS (`PREFER_FAST_BUILD`,
  recorded into the frame's command buffer) - the triangle geometry is never
  touched.
- **Dispersive Fresnel glass** - per-channel IOR 1.50 / 1.52 / 1.54 with
  hero-wavelength sampling, total internal reflection and coloured glass tint.
  All bounces iterate in the ray-gen shader (`maxPipelineRayRecursionDepth = 1`).
- **Noise-free glass in a single frame (ray tracer)** - the first glass
  surface splits the light into reflection and refraction; instead of a random
  choice, a fixed number of the frame's samples follow each branch, weighted
  so their sum is exact. Deeper in the chain the ray only refracts. No
  decision along a path is random, so glass seen through glass is clean
  without temporal accumulation - which is what an animated scene needs.
- **A ray budget fit for a closed room (ray tracer)** - per sample one
  primary ray and one shadow ray where the path ends; the frame's samples
  together cover the lamp's disc, so the penumbra is as smooth as with several
  shadow rays per hit. Mirror reflections are dealt like the glass split: a
  tile reflecting 5 % gets a reflection ray from a few samples, not from all of
  them, and paths that can no longer change the pixel are dropped.
- **Transmissive shadows** - following light through glass properly means
  finding caustic paths, which no shadow ray can do, so glass would cast the
  same black shadow as steel. Instead a shadow ray that meets glass picks up
  its tint, as if the light went straight through one pane. Usually this is a
  single ray: only when glass is in the way does a second one (TLAS instance
  mask: opaque parts only) check what lies behind it.
- **Path tracing with global illumination** - cosine-weighted diffuse
  bounces, Russian roulette, ACES tone mapping. Both the lamp's bulb and the
  ceiling panels are sampled directly (next event estimation), each combined
  with BSDF sampling by multiple importance sampling (power heuristic); the
  room is closed, so all fill light is real bounce light.
- **Caustics on demand (path tracer)** - by default light passes through glass
  as a transmissive shadow, which converges quickly. With caustics on
  (`C`), shadow rays stop at glass and the paths have to find the bulb through
  it themselves: physically right - light focused by the gear teeth - and
  noisy for much longer.
- **SVGF-style a-trous denoiser** - four iterations of an edge-avoiding
  wavelet filter guided by the primary hit's normal and depth, on radiance
  demodulated by the primary-hit albedo (tiles and breadboard holes stay
  pixel-sharp);
  the filter strength follows the per-pixel sample count.
- **Robust inside / outside test** - which side of a surface was hit is
  decided by the geometric normal, the shading uses the smooth one. A smooth
  normal alone would call a grazing exit an entry and corrupt the refraction
  chain.
- Vulkan 1.3 synchronization2 throughout; vertex and index data in
  device-local memory, the small per-frame buffers persistently mapped.

## C++

The project builds with `/std:c++latest` and uses C++23 throughout
(`std::print`, `std::format`, ranges, `std::to_underlying`, designated
initializers, `std::source_location` in Vulkan error messages). C++26 features
are adopted through their feature test macros in `src/cxx26.h` and degrade
gracefully until the toolchain catches up (`std::inplace_vector`,
`= delete("reason")`, constexpr `<cmath>`). GPU-side layout contracts
(`FrameUniforms`, `GpuObj`, `Vertex`, the denoiser push constants) are pinned
with `static_assert`.

## Requirements

- Windows 10/11, x64
- A GPU with Vulkan 1.3 and `VK_KHR_ray_tracing_pipeline` support (NVIDIA RTX,
  AMD RX 6000+, Intel Arc) and recent drivers
- [Vulkan SDK](https://vulkan.lunarg.com/) (the `VULKAN_SDK` environment
  variable must be set - the installer does this)
- Visual Studio 2026 (toolset v145) with the C++ workload

## Building

Open `VulkanRTGlassMechanisms.slnx` and build (x64, Debug or Release). The
pre-build step compiles the GLSL shaders to SPIR-V with the SDK's
`glslangValidator`; the post-build step copies them next to the executable,
where the application looks for them first (then in the working directory).
Debug builds open a console and enable the Khronos validation layer when it is
installed.

Quality and cost are set in `src/config.h`: `RT_SAMPLES_PER_FRAME` (12),
`PT_SAMPLES_PER_FRAME` (6) and `MAX_PATH_LENGTH` (12). Lower the sample counts
on weaker GPUs (multiples of 3; the ray tracer needs at least 6).

## Source layout

The Vulkan side (`vk_context`, `renderer`, `presenter`) and the mechanisms are
platform independent; everything Win32 lives in the `app` files.

| File | Contents |
|------|----------|
| `src/main.cpp` | Entry point, console, error reporting |
| `src/app.h` / `.cpp` | Application class: lifecycle, animation clock, frame loop, actions |
| `src/app_window.cpp` | Win32 window procedures, toolbar, mouse / keyboard |
| `src/mechanism.h`, `src/mechanisms.cpp` | Parts, the mechanism interface, the four mechanisms and their kinematics |
| `src/environment.h` / `.cpp` | The laboratory: room, bench, lamp, glassware |
| `src/profiles.h` / `.cpp` | 2D outlines: involute gears, Geneva wheel, links, discs |
| `src/mesh_builder.h` / `.cpp` | Extrusion of outlines into closed prisms, ear-clipping triangulation, solids of revolution |
| `src/vk_context.h` / `.cpp` | Instance, device, queue, ray tracing entry points, buffer / image / shader helpers |
| `src/renderer.h` / `.cpp` | Both renderers: acceleration structures, images, pipelines, SBT, denoiser, per-frame recording |
| `src/presenter.h` / `.cpp` | Swapchain, frame pacing, blit and present |
| `src/vk_utils.h` / `.cpp` | `vkCheck`, buffer / image handles, synchronization2 barrier batches |
| `src/camera.h` / `.cpp` | Orbit camera |
| `src/gpu_types.h` | Host mirrors of the shader data layouts |
| `src/config.h` | Window size, light, camera, animation and quality constants |
| `shaders/raygen_rt.rgen` | Whitted ray tracing |
| `shaders/raygen_pt.rgen` | Monte Carlo path tracing |
| `shaders/raygen_common.glsl` | Everything both ray-gen shaders share, including the surface patterns |
| `shaders/closesthit.rchit` | Hit attributes: normal, side, material |
| `shaders/atrous.comp` | Denoiser |

## Adding a mechanism

Derive from `Mechanism` in `src/mechanisms.cpp`: build the part meshes in the
constructor (the `Kit` helper wraps the common cases), pose the moving parts
in `advance()`, and append it in `buildMechanisms()`. It gets its own toolbar
button and number key.

## License

MIT License

Copyright (c) 2026 Mykhailo Makarov

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

## Support

If you found this project interesting or useful, you can [support my work on GitHub Sponsors](https://github.com/sponsors/makarov-mm).
