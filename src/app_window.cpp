// Win32 window procedures, the toolbar, mouse and keyboard.
#include "app.h"

#include <stdexcept>
#include <string>

// Themed (visual styles) buttons: bind to version 6 of the common controls.
#ifdef _MSC_VER
#  pragma comment(lib, "comctl32.lib")
#  pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' " \
                          "version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#endif

namespace {
constexpr float ORBIT_SPEED = 0.005f;   // radians per pixel
constexpr float SPEED_STEP  = 1.25f;    // per press of faster / slower

constexpr const wchar_t* MAIN_CLASS = L"VkGlassMechanismsMain";
constexpr const wchar_t* VIEW_CLASS = L"VkGlassMechanismsView";

int xParam(LPARAM lp) noexcept { return static_cast<short>(LOWORD(lp)); }
int yParam(LPARAM lp) noexcept { return static_cast<short>(HIWORD(lp)); }

// Stores the object passed to CreateWindowEx and returns it on later messages.
template <class T>
T* windowSelf(HWND h, UINT msg, LPARAM lp) noexcept {
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
    }
    return reinterpret_cast<T*>(GetWindowLongPtrW(h, GWLP_USERDATA));
}
} // namespace

// =============================================================================
//  Window procedures. They run inside DispatchMessageW, so an exception must
//  not unwind through user32: it is parked and rethrown by the main loop.
// =============================================================================
LRESULT CALLBACK App::mainProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (App* self = windowSelf<App>(h, msg, lp)) {
        try {
            if (const auto result = self->onMainMessage(msg, wp, lp)) return *result;
        } catch (...) {
            self->pendingError_ = std::current_exception();
            return 0;
        }
    }
    if (msg == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(h, msg, wp, lp);
}

LRESULT CALLBACK App::viewProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (App* self = windowSelf<App>(h, msg, lp)) {
        try {
            if (const auto result = self->onViewMessage(msg, wp, lp)) return *result;
        } catch (...) {
            self->pendingError_ = std::current_exception();
            return 0;
        }
    }
    return DefWindowProcW(h, msg, wp, lp);
}

std::optional<LRESULT> App::onMainMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_COMMAND:    if (HIWORD(wp) == BN_CLICKED) onCommand(LOWORD(wp)); return 0;
    case WM_MOUSEWHEEL: onWheel(GET_WHEEL_DELTA_WPARAM(wp) / static_cast<float>(WHEEL_DELTA)); return 0;
    case WM_KEYDOWN:    onKeyDown(wp, lp); return 0;
    case WM_SETFOCUS:   if (viewHwnd_) SetFocus(viewHwnd_); return 0;   // the keyboard always goes to the viewport
    case WM_CLOSE:      quit_ = true; return 0;          // the app tears the window down after the loop
    default:            return std::nullopt;
    }
}

std::optional<LRESULT> App::onViewMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:    onButtonDown(xParam(lp), yParam(lp)); return 0;
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:      onButtonUp(); return 0;
    case WM_MOUSEMOVE:      onMouseMove(xParam(lp), yParam(lp)); return 0;
    case WM_MOUSEWHEEL:     onWheel(GET_WHEEL_DELTA_WPARAM(wp) / static_cast<float>(WHEEL_DELTA)); return 0;
    case WM_KEYDOWN:        onKeyDown(wp, lp); return 0;
    case WM_CAPTURECHANGED: if (reinterpret_cast<HWND>(lp) != viewHwnd_) orbiting_ = false; return 0;
    default:                return std::nullopt;
    }
}

// =============================================================================
//  Window + toolbar
// =============================================================================
void App::createWindow(HINSTANCE hInst) {
    const INITCOMMONCONTROLSEX controls{ sizeof(INITCOMMONCONTROLSEX), ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&controls);

    const WNDCLASSEXW mainClass{
        .cbSize        = sizeof(WNDCLASSEXW),
        .style         = CS_HREDRAW | CS_VREDRAW,
        .lpfnWndProc   = mainProc,
        .hInstance     = hInst,
        .hCursor       = LoadCursorW(nullptr, IDC_ARROW),
        .hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1),
        .lpszClassName = MAIN_CLASS,
    };
    const WNDCLASSEXW viewClass{
        .cbSize        = sizeof(WNDCLASSEXW),
        .style         = CS_HREDRAW | CS_VREDRAW,
        .lpfnWndProc   = viewProc,
        .hInstance     = hInst,
        .hCursor       = LoadCursorW(nullptr, IDC_ARROW),
        .lpszClassName = VIEW_CLASS,
    };
    if (!RegisterClassExW(&mainClass) || !RegisterClassExW(&viewClass))
        throw std::runtime_error("RegisterClassEx failed");

    // Fixed-size window (no resize) keeps the swapchain logic simple.
    constexpr DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT rect{ 0, 0, static_cast<LONG>(WIDTH), static_cast<LONG>(TOOLBAR_H + HEIGHT) };
    AdjustWindowRect(&rect, style, FALSE);

    hwnd_ = CreateWindowExW(0, MAIN_CLASS, L"Vulkan Ray Traced Glass Mechanisms", style,
        CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left, rect.bottom - rect.top,
        nullptr, nullptr, hInst, this);
    if (!hwnd_) throw std::runtime_error("CreateWindowEx failed (main window)");

    viewHwnd_ = CreateWindowExW(0, VIEW_CLASS, L"", WS_CHILD | WS_VISIBLE,
        0, static_cast<int>(TOOLBAR_H), static_cast<int>(WIDTH), static_cast<int>(HEIGHT),
        hwnd_, nullptr, hInst, this);
    if (!viewHwnd_) throw std::runtime_error("CreateWindowEx failed (viewport)");

    createToolbar(hInst);

    ShowWindow(hwnd_, SW_SHOW);
    UpdateWindow(hwnd_);
    SetFocus(viewHwnd_);
}

void App::destroyWindow() noexcept {
    if (hwnd_) {
        // Detach first: DestroyWindow sends messages while this object is being destroyed.
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
        if (viewHwnd_) SetWindowLongPtrW(viewHwnd_, GWLP_USERDATA, 0);
        DestroyWindow(hwnd_);   // also destroys the child viewport and the toolbar buttons
        hwnd_ = viewHwnd_ = nullptr;
    }
    if (font_) DeleteObject(font_);
    font_ = nullptr;
}

void App::createToolbar(HINSTANCE hInst) {
    // The system's message font (Segoe UI on current Windows).
    NONCLIENTMETRICSW metrics{};
    metrics.cbSize = sizeof(metrics);
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0))
        font_ = CreateFontIndirectW(&metrics.lfMessageFont);

    constexpr int height = 28, gap = 4, y = (static_cast<int>(TOOLBAR_H) - height) / 2;
    int x = 6;

    auto button = [&](int id, const wchar_t* text, int width, DWORD style = BS_PUSHBUTTON) {
        HWND b = CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | style,
            x, y, width, height, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hInst, nullptr);
        if (font_) SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
        x += width + gap;
        return b;
    };
    auto separator = [&] { x += 10; };

    // One push-like radio button per mechanism: the pressed one is on stage.
    for (std::size_t i = 0; i < mechanisms_.size(); ++i) {
        const std::wstring name(mechanisms_[i]->name());
        button(ID_MECHANISM_BASE + static_cast<int>(i), name.c_str(), 112,
               BS_AUTORADIOBUTTON | BS_PUSHLIKE | (i == 0 ? WS_GROUP : 0));
    }
    separator();
    pauseButton_ = button(ID_PAUSE, L"", 64, BS_PUSHBUTTON | WS_GROUP);
    button(ID_REVERSE, L"Reverse", 70);
    button(ID_SLOWER, L"Slower", 60);
    button(ID_FASTER, L"Faster", 60);
    separator();
    variantButton_  = button(ID_VARIANT, L"", 104);
    separator();
    rendererButton_ = button(ID_RENDERER, L"", 160);
    denoiserButton_ = button(ID_DENOISER, L"", 100);
    causticsButton_ = button(ID_CAUSTICS, L"", 96);

    refreshToolbar();
}

void App::refreshToolbar() {
    const int first = ID_MECHANISM_BASE;
    CheckRadioButton(hwnd_, first, first + static_cast<int>(mechanisms_.size()) - 1, first + static_cast<int>(current_));

    SetWindowTextW(pauseButton_, paused_ ? L"Run" : L"Pause");

    const std::wstring variant(mechanism().variant());
    SetWindowTextW(variantButton_, variant.empty() ? L"No variants" : variant.c_str());
    EnableWindow(variantButton_, !variant.empty());

    SetWindowTextW(rendererButton_, choice_ == RendererChoice::Auto       ? L"Renderer: auto"
                                  : choice_ == RendererChoice::RayTracing ? L"Renderer: ray tracing"
                                                                          : L"Renderer: path tracing");
    SetWindowTextW(denoiserButton_, denoise_ ? L"Denoiser: on" : L"Denoiser: off");
    SetWindowTextW(causticsButton_, caustics_ ? L"Caustics: on" : L"Caustics: off");
}

void App::onCommand(int id) {
    if (id >= ID_MECHANISM_BASE && id < ID_MECHANISM_BASE + static_cast<int>(mechanisms_.size())) {
        selectMechanism(static_cast<std::size_t>(id - ID_MECHANISM_BASE));
    } else {
        switch (id) {
        case ID_PAUSE:    togglePause();                  break;
        case ID_REVERSE:  reverse();                      break;
        case ID_SLOWER:   changeSpeed(1.0f / SPEED_STEP); break;
        case ID_FASTER:   changeSpeed(SPEED_STEP);        break;
        case ID_VARIANT:  nextVariant();                  break;
        case ID_RENDERER: nextRenderer();                 break;
        case ID_DENOISER: toggleDenoiser();               break;
        case ID_CAUSTICS: toggleCaustics();               break;
        default:          break;
        }
    }
    SetFocus(viewHwnd_);   // keep the keyboard shortcuts working after a button click
}

// =============================================================================
//  Keyboard and mouse
// =============================================================================
void App::onKeyDown(WPARAM key, LPARAM flags) {
    const bool repeat = (flags & (1 << 30)) != 0;   // auto-repeat while the key is held

    // Speed keys repeat; everything else acts once per press.
    switch (key) {
    case VK_UP:   case VK_OEM_PLUS:  case VK_ADD:      changeSpeed(SPEED_STEP);        return;
    case VK_DOWN: case VK_OEM_MINUS: case VK_SUBTRACT: changeSpeed(1.0f / SPEED_STEP); return;
    default: break;
    }
    if (repeat) return;

    if (key >= '1' && key <= '9') {
        selectMechanism(static_cast<std::size_t>(key - '1'));
        return;
    }
    switch (key) {
    case VK_ESCAPE: quit_ = true;     break;
    case VK_SPACE:  togglePause();    break;
    case 'R':       reverse();        break;
    case 'M':       nextVariant();    break;
    case 'T':       nextRenderer();   break;
    case 'D':       toggleDenoiser(); break;
    case 'C':       toggleCaustics(); break;
    default:        break;
    }
}

void App::onWheel(float steps) {
    camera_.zoom(steps);
    resetAccum_ = true;
}

// Either mouse button orbits the camera.
void App::onButtonDown(int x, int y) {
    orbiting_  = true;
    lastMouse_ = { x, y };
    SetCapture(viewHwnd_);
    SetFocus(viewHwnd_);
}

void App::onButtonUp() {
    orbiting_ = false;
    ReleaseCapture();
}

void App::onMouseMove(int x, int y) {
    if (!orbiting_) return;
    const int dx = x - lastMouse_.x;
    const int dy = y - lastMouse_.y;
    lastMouse_ = { x, y };
    camera_.orbit(static_cast<float>(dx) * ORBIT_SPEED, static_cast<float>(dy) * ORBIT_SPEED);
    resetAccum_ = true;
}
