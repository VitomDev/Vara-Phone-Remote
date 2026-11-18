#include "app/laser_overlay.h"

#include "core/input.h"

#include <shellscalingapi.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace vara {

namespace {

constexpr wchar_t kDotClass[] = L"VaraLaserDot";
constexpr wchar_t kSpotClass[] = L"VaraLaserSpot";
constexpr DWORD kOverlayStyle = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
// How dark the spotlight makes the rest of the screen (of 255).
constexpr BYTE kSpotDim = 170;

RECT MonitorAt(double x, double y) {
    MONITORINFO info{sizeof(info)};
    GetMonitorInfoW(MonitorFromPoint({static_cast<LONG>(x), static_cast<LONG>(y)}, MONITOR_DEFAULTTONEAREST), &info);
    return info.rcMonitor;
}

int DotSizeFor(double x, double y) {
    UINT dpiX = 96, dpiY = 96;
    HMONITOR monitor = MonitorFromPoint({static_cast<LONG>(x), static_cast<LONG>(y)}, MONITOR_DEFAULTTONEAREST);
    GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY);
    return MulDiv(34, static_cast<int>(dpiX), 96);
}

}  // namespace

LaserOverlay::~LaserOverlay() {
    if (dot_) DestroyWindow(dot_);
    if (spot_) DestroyWindow(spot_);
}

bool LaserOverlay::Create(HINSTANCE instance) {
    instance_ = instance;
    WNDCLASSEXW dotClass{sizeof(dotClass)};
    dotClass.lpfnWndProc = DefWindowProcW;
    dotClass.hInstance = instance;
    dotClass.lpszClassName = kDotClass;
    WNDCLASSEXW spotClass = dotClass;
    spotClass.lpszClassName = kSpotClass;
    spotClass.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    if (!RegisterClassExW(&dotClass) || !RegisterClassExW(&spotClass)) return false;
    dot_ = CreateWindowExW(kOverlayStyle, kDotClass, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, nullptr);
    spot_ = CreateWindowExW(kOverlayStyle, kSpotClass, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, nullptr);
    if (!dot_ || !spot_) return false;
    SetLayeredWindowAttributes(spot_, 0, kSpotDim, LWA_ALPHA);
    POINT cursor{};
    GetCursorPos(&cursor);
    x_ = cursor.x;
    y_ = cursor.y;
    return true;
}

void LaserOverlay::SetMode(LaserMode mode) {
    if (mode == mode_) return;
    if (mode_ == LaserMode::Off) {
        // Start where the mouse cursor is: that is where people look.
        POINT cursor{};
        GetCursorPos(&cursor);
        x_ = cursor.x;
        y_ = cursor.y;
    }
    mode_ = mode;
    ShowWindow(dot_, SW_HIDE);
    ShowWindow(spot_, SW_HIDE);
    spotMonitor_ = {};
    dotSize_ = 0;
    if (mode_ != LaserMode::Off) Place();
}

void LaserOverlay::MoveBy(double dx, double dy) {
    x_ += dx;
    y_ += dy;
    ClampToMonitors(x_, y_);
    if (mode_ != LaserMode::Off) Place();
}

void LaserOverlay::MoveTo(POINT point) {
    x_ = point.x;
    y_ = point.y;
    if (mode_ != LaserMode::Off) Place();
}

void LaserOverlay::Center() {
    const RECT monitor = MonitorAt(x_, y_);
    x_ = (monitor.left + monitor.right) / 2.0;
    y_ = (monitor.top + monitor.bottom) / 2.0;
    if (mode_ != LaserMode::Off) Place();
}

void LaserOverlay::KeepOnTop() {
    if (mode_ == LaserMode::Off) return;
    HWND window = mode_ == LaserMode::Dot ? dot_ : spot_;
    SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void LaserOverlay::Place() {
    const int x = static_cast<int>(std::lround(x_));
    const int y = static_cast<int>(std::lround(y_));
    if (mode_ == LaserMode::Dot) {
        const int size = DotSizeFor(x_, y_);
        if (size != dotSize_) {
            dotSize_ = size;
            DrawDot();
        }
        SetWindowPos(dot_, HWND_TOPMOST, x - dotSize_ / 2, y - dotSize_ / 2, 0, 0,
                     SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        return;
    }
    // Spotlight: a dark window over the monitor with a round hole.
    const RECT monitor = MonitorAt(x_, y_);
    const int width = monitor.right - monitor.left;
    const int height = monitor.bottom - monitor.top;
    if (!EqualRect(&monitor, &spotMonitor_)) {
        spotMonitor_ = monitor;
        SetWindowPos(spot_, HWND_TOPMOST, monitor.left, monitor.top, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    const int radius = std::max(60, height / 7);
    HRGN region = CreateRectRgn(0, 0, width, height);
    HRGN hole = CreateEllipticRgn(x - monitor.left - radius, y - monitor.top - radius, x - monitor.left + radius,
                                  y - monitor.top + radius);
    CombineRgn(region, region, hole, RGN_DIFF);
    DeleteObject(hole);
    // The window owns the region from here on.
    SetWindowRgn(spot_, region, TRUE);
}

void LaserOverlay::DrawDot() {
    // A red dot with a soft glow, drawn once per size as premultiplied BGRA.
    const int size = dotSize_;
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), size, -size, 1, 32, BI_RGB};
    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HDC dc = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap) {
        DeleteDC(dc);
        ReleaseDC(nullptr, screen);
        return;
    }
    auto* pixels = static_cast<uint32_t*>(bits);
    const float center = size / 2.0f;
    const float core = size * 0.2f;
    const float glow = size * 0.5f;
    for (int row = 0; row < size; ++row) {
        for (int col = 0; col < size; ++col) {
            const float distance = std::hypot(col + 0.5f - center, row + 0.5f - center);
            float alpha;
            float r = 255, g = 30, b = 40;
            if (distance <= core) {
                alpha = 1.0f;
                // A brighter middle, like a real laser spot.
                const float hot = 1.0f - distance / core;
                g += 180 * hot * hot;
                b += 170 * hot * hot;
            } else if (distance < glow) {
                const float t = 1.0f - (distance - core) / (glow - core);
                alpha = 0.55f * t * t;
            } else {
                alpha = 0;
            }
            const auto channel = [&](float value) { return static_cast<uint32_t>(std::min(255.0f, value) * alpha + 0.5f); };
            pixels[row * size + col] = (static_cast<uint32_t>(alpha * 255 + 0.5f) << 24) | (channel(r) << 16) |
                                       (channel(g) << 8) | channel(b);
        }
    }
    HGDIOBJ previous = SelectObject(dc, bitmap);
    POINT source{0, 0};
    SIZE extent{size, size};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(dot_, screen, nullptr, &extent, dc, &source, 0, &blend, ULW_ALPHA);
    SelectObject(dc, previous);
    DeleteObject(bitmap);
    DeleteDC(dc);
    ReleaseDC(nullptr, screen);
}

}  // namespace vara
