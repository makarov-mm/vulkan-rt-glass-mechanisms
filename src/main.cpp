// -----------------------------------------------------------------------------
//  Vulkan Ray Traced Glass Mechanisms (VK_KHR_ray_tracing_pipeline)
//
//  - Mechanisms made of glass -- a planetary gearset, a gear train, a
//    slider-crank and a Geneva drive -- animated in real time.
//  - A procedural laboratory around them: tiled room, optical breadboard,
//    bench lamp, glassware.
//  - Every part is a rigid TLAS instance over a static BLAS: animation only
//    rewrites the instance buffer and rebuilds the TLAS each frame.
//  - Whitted ray tracing while the mechanism runs, Monte Carlo path tracing
//    with an SVGF-style a-trous denoiser once it is paused.
//  - Pure Win32 window and toolbar; no GLFW / GLM / ImGui.
// -----------------------------------------------------------------------------
#include "platform.h"

#include <cstdio>
#include <exception>
#include <print>
#include <string>
#include <string_view>

#include "app.h"
#include "config.h"

namespace {
// Debug builds open a console for the validation output; release builds only
// attach to the console they were started from, if any.
void attachConsole() {
    BOOL attached = FALSE;
    if constexpr (ENABLE_VALIDATION) attached = AllocConsole();
    else                             attached = AttachConsole(ATTACH_PARENT_PROCESS);
    if (!attached) return;
    SetConsoleOutputCP(CP_UTF8);
    FILE* f = nullptr;
    freopen_s(&f, "CONOUT$", "w", stdout);
    freopen_s(&f, "CONOUT$", "w", stderr);
}

// Exception messages are UTF-8 (/utf-8, file paths): MessageBoxW needs UTF-16.
std::wstring widen(std::string_view utf8) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), w.data(), n);
    return w;
}
} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {
    attachConsole();

    try {
        App app;
        app.run(hInst);
        return 0;
    } catch (const std::exception& e) {
        std::println(stderr, "FATAL: {}", e.what());
        MessageBoxW(nullptr, widen(e.what()).c_str(), L"Vulkan Ray Traced Glass Mechanisms - Error", MB_OK | MB_ICONERROR);
        return 1;
    }
}
