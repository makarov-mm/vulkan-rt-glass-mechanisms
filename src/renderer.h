#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

#include <vulkan/vulkan.h>

#include "camera.h"
#include "config.h"
#include "cxx26.h"
#include "gpu_types.h"
#include "mechanism.h"
#include "mesh_builder.h"
#include "vk_context.h"

// The two renderers; the value indexes Renderer's per-renderer state.
enum class RenderMode : uint8_t {
    RayTracing  = 0,   // Whitted: clean within one frame, used while parts move
    PathTracing = 1,   // Monte Carlo + denoiser: converges once everything rests
};
inline constexpr std::size_t RENDER_MODES = 2;

// Everything one frame of the renderer depends on.
struct FrameDesc {
    const OrbitCamera&    camera;
    std::span<const Part> environment;           // the laboratory (static)
    std::span<const Part> parts;                 // the mechanism on stage
    RenderMode mode            = RenderMode::RayTracing;
    bool   sceneChanged        = false;         // parts moved: rewrite the instances and rebuild the TLAS
    bool   restartAccumulation = false;         // anything changed since the last frame
    bool   denoise             = true;          // filter the path-traced image
    bool   caustics            = false;         // path tracer: light through glass as true caustics
};

// =============================================================================
//  Two hardware ray tracing renderers over one scene: Whitted ray tracing and
//  Monte Carlo path tracing with an SVGF-style a-trous denoiser. Each frame
//  runs one of them; scene, camera, TLAS and uniforms are shared.
//
//  One BLAS per mesh, built once. Every part is a TLAS instance with its own
//  rigid transform, colour and material, so animating a mechanism only
//  rewrites the instance buffer and rebuilds the TLAS -- the triangle
//  geometry is never touched.
// =============================================================================
class Renderer {
public:
    // `meshes` holds every mesh of the application: one BLAS is built for each.
    Renderer(VulkanContext& vk, const MeshBuilder& meshes, const std::filesystem::path& shaderDir);
    ~Renderer();

    Renderer(const Renderer&)            = CXX26_DELETED("owns raw Vulkan handles; a copy would destroy them twice");
    Renderer& operator=(const Renderer&) = CXX26_DELETED("owns raw Vulkan handles; a copy would destroy them twice");

    // Writes this frame's host-visible data and records the frame into `c`.
    // The GPU must be done with the previous frame (one frame in flight).
    // Afterwards output() is in TRANSFER_SRC_OPTIMAL, ready to be blitted or
    // copied.
    void render(VkCommandBuffer c, const FrameDesc& frame);

    // The image the last render() drew into.
    [[nodiscard]] VkImage output() const noexcept { return views_[active_].output.image; }
    [[nodiscard]] static constexpr VkExtent2D extent() noexcept { return { WIDTH, HEIGHT }; }

private:
    // One renderer: its images, pipeline and shader binding table.
    struct View {
        Image output;    // rgba8, display-referred: blitted into the window
        Image accum;     // rgba32f, rgb = running mean, a = sample count
        Image history;   // rgba32f, xyz = previous primary hit, w = glass signature (PT)

        VkDescriptorSet descSet  = VK_NULL_HANDLE;
        VkPipeline      pipeline = VK_NULL_HANDLE;

        Buffer sbt;
        VkStridedDeviceAddressRegionKHR rgenRegion{}, missRegion{}, hitRegion{}, callRegion{};
    };

    // One mesh on the GPU.
    struct Blas {
        VkAccelerationStructureKHR handle     = VK_NULL_HANDLE;
        Buffer                     buffer;
        VkDeviceAddress            address    = 0;
        uint32_t                   firstIndex = 0;   // slice of the shared index buffer (closest-hit lookup)
    };

    // ---- Setup --------------------------------------------------------------
    void createGeometry(const MeshBuilder& meshes);
    void createAccelStructures(const MeshBuilder& meshes);
    void createImages();
    void createDescriptors();
    void createRayTracingPipelines(const std::filesystem::path& shaderDir);
    void createShaderBindingTables();
    void createDenoiser(const std::filesystem::path& shaderDir);
    void destroy() noexcept;   // idempotent; also runs when the constructor throws halfway

    // ---- Per frame ----------------------------------------------------------
    void writeUniforms(const FrameDesc& frame);
    void writeInstances(std::span<const Part> environment, std::span<const Part> parts);   // host side: instance + object data buffers
    void recordTlasBuild(VkCommandBuffer c);            // device side: rebuild the TLAS from them
    void recordTrace(VkCommandBuffer c);
    void recordDenoise(VkCommandBuffer c);
    void recordOutputReady(VkCommandBuffer c, bool denoised);

    VulkanContext& vk_;

    // ---- Geometry and acceleration structures -------------------------------
    Buffer vertexBuffer_, indexBuffer_;      // device-local, shared by all BLASes
    std::vector<Blas> blas_;                 // indexed by MeshId
    Buffer instanceBuffer_;                  // host-visible, MAX_INSTANCES entries
    Buffer objectBuffer_;                    // host-visible, GpuObj per instance
    Buffer scratch_;                         // BLAS builds at startup, then every TLAS rebuild
    VkDeviceAddress scratchAddress_ = 0;     // aligned to minAccelerationStructureScratchOffsetAlignment

    VkAccelerationStructureKHR         tlas_ = VK_NULL_HANDLE;
    Buffer                             tlasBuffer_;
    VkAccelerationStructureGeometryKHR tlasGeometry_{};
    uint32_t                           instanceCount_ = 0;
    bool                               tlasBuilt_     = false;

    // ---- Frame uniforms and temporal accumulation -----------------------------
    Buffer   ubo_;                  // host-visible
    uint32_t accumFrame_   = 0;     // restarts whenever something changed
    uint32_t totalFrame_   = 0;     // never restarts (drives RNG decorrelation)
    bool     accumulating_ = false;

    // ---- Renderers ----------------------------------------------------------
    std::array<View, RENDER_MODES> views_{};   // indexed by RenderMode
    std::size_t                    active_ = 0;   // the renderer of the current frame
    VkDescriptorSetLayout   descLayout_     = VK_NULL_HANDLE;
    VkDescriptorPool        descPool_       = VK_NULL_HANDLE;
    VkPipelineLayout        pipelineLayout_ = VK_NULL_HANDLE;

    // ---- Denoiser (path tracer only, edge-avoiding a-trous) -------------------
    Image guide_;           // rgba32f: xyz = primary normal, w = depth (0 = sky, < 0 = glass)
    Image albedo_;          // rgba8:   primary-hit albedo for demodulation
    Image ping_, pong_;     // rgba32f a-trous intermediates

    static constexpr uint32_t DENOISE_SETS = 3;   // 0: accum->ping, 1: ping->pong, 2: pong->ping
    VkDescriptorSetLayout                     denoiseSetLayout_ = VK_NULL_HANDLE;
    std::array<VkDescriptorSet, DENOISE_SETS> denoiseSets_{};
    VkPipelineLayout               denoiseLayout_    = VK_NULL_HANDLE;
    VkPipeline                     denoisePipeline_  = VK_NULL_HANDLE;
};
