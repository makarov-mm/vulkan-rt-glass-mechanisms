// Lifecycle, frame loop and actions.
#include "app.h"

#include <algorithm>
#include <array>
#include <format>
#include <string>
#include <system_error>
#include <utility>

namespace {
std::filesystem::path executableDir() {
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (n == 0) return {};
        if (n < path.size()) { path.resize(n); break; }
        path.resize(path.size() * 2);   // truncated: long path
    }
    return std::filesystem::path(path).parent_path();
}
} // namespace

App::~App() {
    // Vulkan first (the surface refers to the viewport window), then the window.
    presenter_.reset();
    renderer_.reset();
    vk_.reset();
    destroyWindow();
}

void App::run(HINSTANCE hInst) {
    // All geometry is generated up front: the laboratory, then whatever the
    // mechanisms need.
    MeshBuilder meshes;
    environment_ = buildEnvironment(meshes);
    mechanisms_  = buildMechanisms(meshes);

    createWindow(hInst);   // the toolbar lists the mechanisms
    initVulkan(meshes);
    mainLoop();
}

std::filesystem::path App::assetDir(const wchar_t* name) {
    std::error_code ec;
    if (auto dir = executableDir() / name; std::filesystem::is_directory(dir, ec)) return dir;
    return name;
}

void App::initVulkan(const MeshBuilder& meshes) {
    constexpr std::array<const char*, 2> surfaceExtensions{ VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME };
    vk_.emplace(surfaceExtensions, [this](VkInstance instance) {
        const VkWin32SurfaceCreateInfoKHR ci{
            .sType     = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR,
            .hinstance = GetModuleHandleW(nullptr),
            .hwnd      = viewHwnd_,   // the swapchain lives in the viewport child window
        };
        VkSurfaceKHR surface = VK_NULL_HANDLE;
        vkCheck(vkCreateWin32SurfaceKHR(instance, &ci, nullptr, &surface), "vkCreateWin32SurfaceKHR");
        return surface;
    });
    renderer_.emplace(*vk_, meshes, assetDir(L"shaders"));
    presenter_.emplace(*vk_, VkExtent2D{ WIDTH, HEIGHT });
}

void App::mainLoop() {
    MSG msg{};
    lastTick_ = titleTick_ = Clock::now();
    while (!quit_) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) quit_ = true;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (pendingError_) std::rethrow_exception(std::exchange(pendingError_, nullptr));
        if (quit_) break;

        // Nothing is visible while minimized: sleep until a message arrives
        // instead of spinning on a zero-sized swapchain.
        if (IsIconic(hwnd_)) { WaitMessage(); continue; }

        drawFrame();
    }
}

RenderMode App::renderMode() const noexcept {
    switch (choice_) {
    case RendererChoice::RayTracing:  return RenderMode::RayTracing;
    case RendererChoice::PathTracing: return RenderMode::PathTracing;
    default:                          return paused_ ? RenderMode::PathTracing : RenderMode::RayTracing;
    }
}

void App::drawFrame() {
    const auto frame = presenter_->beginFrame();
    if (!frame) return;

    // Animation clock. A long gap (window dragged, breakpoint) must not make
    // the mechanism jump.
    const Clock::time_point now = Clock::now();
    const double dt = std::min(std::chrono::duration<double>(now - lastTick_).count(), 0.1);
    lastTick_ = now;
    if (!paused_) {
        mechanism().advance(static_cast<double>(direction_ * speed_) * dt);
        sceneDirty_ = true;
    }

    const RenderMode mode = renderMode();
    if (std::exchange(lastMode_, mode) != mode) resetAccum_ = true;   // the renderers keep separate histories

    // The previous frame has finished (beginFrame waited for it), so the
    // renderer can rewrite its host-visible buffers without racing the GPU.
    // Accumulation only ever runs while nothing moves.
    const bool sceneChanged = std::exchange(sceneDirty_, false);
    const bool restart      = std::exchange(resetAccum_, false) || sceneChanged;
    renderer_->render(frame->cmd, {
        .camera              = camera_,
        .environment         = environment_,
        .parts               = mechanism().parts(),
        .mode                = mode,
        .sceneChanged        = sceneChanged,
        .restartAccumulation = restart,
        .denoise             = denoise_,
        .caustics            = caustics_,
    });

    const std::array<VkImage, 1> output{ renderer_->output() };
    presenter_->endFrame(*frame, output, Renderer::extent());

    ++titleFrames_;
    updateTitle(now);
}

void App::updateTitle(Clock::time_point now) {
    const double elapsed = std::chrono::duration<double>(now - titleTick_).count();
    if (elapsed < 0.5) return;

    const wchar_t* renderer = (renderMode() == RenderMode::PathTracing) ? L"path tracing" : L"ray tracing";
    const std::wstring title = std::format(L"Vulkan Ray Traced Glass Mechanisms  |  {}: {}  |  {}{}  |  {:.0f} fps",
        mechanism().name(), mechanism().status(), renderer, paused_ ? L", paused" : L"", titleFrames_ / elapsed);
    SetWindowTextW(hwnd_, title.c_str());

    titleTick_   = now;
    titleFrames_ = 0;
}

// =============================================================================
//  Actions
// =============================================================================
void App::selectMechanism(std::size_t index) {
    if (index >= mechanisms_.size() || index == current_) return;
    current_    = index;
    sceneDirty_ = true;   // a different set of instances
    refreshToolbar();
}

void App::togglePause() {
    paused_ = !paused_;
    refreshToolbar();
}

void App::reverse() noexcept {
    direction_ = -direction_;
}

void App::changeSpeed(float factor) noexcept {
    speed_ = std::clamp(speed_ * factor, MIN_SPEED, MAX_SPEED);
}

void App::nextVariant() {
    mechanism().nextVariant();
    refreshToolbar();
}

void App::nextRenderer() {
    choice_ = (choice_ == RendererChoice::Auto)       ? RendererChoice::RayTracing
            : (choice_ == RendererChoice::RayTracing) ? RendererChoice::PathTracing
                                                      : RendererChoice::Auto;
    refreshToolbar();
}

void App::toggleDenoiser() {
    denoise_ = !denoise_;
    refreshToolbar();
}

void App::toggleCaustics() {
    caustics_   = !caustics_;
    resetAccum_ = true;   // a different estimator: start over
    refreshToolbar();
}
