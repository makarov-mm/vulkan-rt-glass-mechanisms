#pragma once
#include "platform.h"   // first: windows.h, Vulkan Win32

#include <chrono>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

#include "camera.h"
#include "config.h"
#include "cxx26.h"
#include "environment.h"
#include "mechanism.h"
#include "presenter.h"
#include "renderer.h"
#include "vk_context.h"

// Toolbar control ids.
enum ControlId : int {
    ID_MECHANISM_BASE = 200,   // 200..: one button per mechanism
    ID_PAUSE          = 220,
    ID_REVERSE        = 221,
    ID_SLOWER         = 222,
    ID_FASTER         = 223,
    ID_VARIANT        = 230,
    ID_RENDERER       = 231,
    ID_DENOISER       = 232,
    ID_CAUSTICS       = 233,
};

// Which renderer draws the frame. Auto plays to the strengths of both: ray
// tracing while the mechanism runs, path tracing once it is paused.
enum class RendererChoice { Auto, RayTracing, PathTracing };

// =============================================================================
//  The application: Win32 window + toolbar, the animation clock and the frame
//  loop that drives the ray tracing renderers.
//
//  Implementation is split by concern:
//    app.cpp          lifecycle, frame loop, actions
//    app_window.cpp   window procedures, toolbar, mouse / keyboard
//  The Vulkan side (vk_context, renderer, presenter) and the mechanisms know
//  nothing about Win32.
// =============================================================================
class App {
public:
    App() = default;
    ~App();

    App(const App&)            = CXX26_DELETED("App owns the window and the Vulkan objects; copying would destroy them twice");
    App& operator=(const App&) = CXX26_DELETED("App owns the window and the Vulkan objects; copying would destroy them twice");

    void run(HINSTANCE hInst);

private:
    using Clock = std::chrono::steady_clock;

    // ---- Win32 --------------------------------------------------------------
    HWND  hwnd_     = nullptr;   // main window (hosts the toolbar)
    HWND  viewHwnd_ = nullptr;   // child window the swapchain presents into
    HFONT font_     = nullptr;   // toolbar font
    HWND  pauseButton_ = nullptr, variantButton_ = nullptr, rendererButton_ = nullptr, denoiserButton_ = nullptr,
          causticsButton_ = nullptr;
    bool  quit_ = false;
    std::exception_ptr pendingError_;   // thrown inside a window procedure, rethrown by the main loop

    // ---- Camera -------------------------------------------------------------
    OrbitCamera camera_;
    bool  orbiting_ = false;
    POINT lastMouse_{};

    // ---- Mechanisms and animation -------------------------------------------
    std::vector<Part>                       environment_;   // the laboratory
    std::vector<std::unique_ptr<Mechanism>> mechanisms_;
    std::size_t current_   = 0;
    bool        paused_    = false;
    float       speed_     = DEFAULT_SPEED;   // input shaft, radians per second
    float       direction_ = 1.0f;
    Clock::time_point lastTick_ = Clock::now();

    // ---- Rendering ----------------------------------------------------------
    RendererChoice choice_   = RendererChoice::Auto;
    RenderMode     lastMode_ = RenderMode::RayTracing;
    bool denoise_    = true;
    bool caustics_   = false;  // path tracer: true caustics instead of transmissive shadows
    bool sceneDirty_ = true;   // parts moved: instances and TLAS need a rebuild
    bool resetAccum_ = true;   // restart temporal accumulation next frame

    // ---- Title bar statistics -----------------------------------------------
    Clock::time_point titleTick_ = Clock::now();
    int               titleFrames_ = 0;

    // ---- Vulkan (created in this order, destroyed in reverse) ---------------
    std::optional<VulkanContext> vk_;
    std::optional<Renderer>      renderer_;
    std::optional<Presenter>     presenter_;

    // =========================================================================
    //  app.cpp
    // =========================================================================
    void initVulkan(const MeshBuilder& meshes);
    void mainLoop();
    void drawFrame();
    void updateTitle(Clock::time_point now);

    // Directory `name` (shaders) next to the executable -- where the
    // post-build step copies it -- or else relative to the working directory.
    [[nodiscard]] static std::filesystem::path assetDir(const wchar_t* name);

    [[nodiscard]] Mechanism& mechanism() noexcept { return *mechanisms_[current_]; }
    [[nodiscard]] RenderMode renderMode() const noexcept;

    // Actions (toolbar and keyboard)
    void selectMechanism(std::size_t index);
    void togglePause();
    void reverse() noexcept;
    void changeSpeed(float factor) noexcept;
    void nextVariant();
    void nextRenderer();
    void toggleDenoiser();
    void toggleCaustics();

    // =========================================================================
    //  app_window.cpp
    // =========================================================================
    static LRESULT CALLBACK mainProc(HWND h, UINT msg, WPARAM wp, LPARAM lp);
    static LRESULT CALLBACK viewProc(HWND h, UINT msg, WPARAM wp, LPARAM lp);
    [[nodiscard]] std::optional<LRESULT> onMainMessage(UINT msg, WPARAM wp, LPARAM lp);   // nullopt: default handling
    [[nodiscard]] std::optional<LRESULT> onViewMessage(UINT msg, WPARAM wp, LPARAM lp);

    void createWindow(HINSTANCE hInst);
    void destroyWindow() noexcept;
    void createToolbar(HINSTANCE hInst);
    void refreshToolbar();   // captions and check marks follow the state

    void onCommand(int id);
    void onKeyDown(WPARAM key, LPARAM flags);
    void onWheel(float steps);
    void onButtonDown(int x, int y);
    void onButtonUp();
    void onMouseMove(int x, int y);
};
